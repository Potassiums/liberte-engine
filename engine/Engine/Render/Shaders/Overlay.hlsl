// What an editor shows over a finished picture: a grid on the ground, lines around what is selected, and any others.
#include "Scene.hlsli"

// --- the mask: which pixels belong to what is outlined ---

Texture2D<float> g_SceneDepth : register(t20, space2);

struct Masked
{
	precise float4 Position : SV_Position;
	float2 Uv : TEXCOORD0;
	float Opacity : OPACITY;
	nointerpolation uint Material : MATERIAL;
	nointerpolation float Strength : STRENGTH;
};

Masked MaskVertex(VertexInput input, uint index : SV_InstanceID)
{
	const Instance instance = g_Instances[g_Drawn[index]];
	Masked output;
	output.Position = mul(g_Frame.ClipFromWorld, float4(ToWorld(instance, input.Position), 1));
	output.Uv = PlaceUv(g_Materials[instance.Material], input.Uv);
	output.Opacity = input.Color.a * g_Materials[instance.Material].Color.a;
	output.Material = instance.Material;
	output.Strength = instance.Outline * 0.5;
	return output;
}

// Red: half for what is selected, all for the main one. Green: how much of that is not behind something else.
float2 MaskPixel(Masked input) : SV_Target
{
	CutOut(g_Materials[input.Material], input.Uv, input.Opacity);
	const bool isSeen = input.Position.z >= g_SceneDepth.Load(int3(input.Position.xy, 0)) * 0.999;
	return float2(input.Strength, isSeen ? 1 : 0);
}

// --- over the picture ---

[[vk::push_constant]] ConstantBuffer<OverlayPush> g_Push;
Texture2D<float> g_Depth : register(t0, space0);
Texture2D<float2> g_Mask : register(t1, space0);

// How much of a pixel a line covers that lies at zero; both in the same unit.
float LineOver(float distance, float pixel, float width)
{
	return saturate(0.5 * width + 0.5 - abs(distance) / pixel);
}

// Lines `step` apart in both ways. They fade before they are so near to each other that they flicker.
float GridOver(float2 place, float2 pixel, float step)
{
	const float2 away = place - round(place / step) * step;
	const float2 fade = saturate((step / pixel - 4) / 12);
	return max(LineOver(away.x, pixel.x, 1) * fade.x, LineOver(away.y, pixel.y, 1) * fade.y);
}

float4 GroundGrid(float2 pixel)
{
	const float2 clip = pixel * g_Frame.PixelSize * float2(2, -2) + float2(-1, 1);
	float4 at = mul(g_Frame.WorldFromClip, float4(clip, 1, 1));
	at /= at.w;
	const float3 way = g_Frame.IsOrthographic ? g_Frame.CameraForward : normalize(at.xyz - g_Frame.CameraPosition);
	const float distance = -at.y / way.y;
	if (!(distance > 0) || abs(way.y) < 1e-5)
		return 0;
	const float3 ground = at.xyz + way * distance;
	const float4 hit = mul(g_Frame.ClipFromWorld, float4(ground, 1));
	// A floor that lies on the ground hides it: lines through each other would flicker.
	// Where nothing is it goes on beyond the farthest thing, at which a view without perspective ends.
	const float thing = g_Depth.Load(int3(pixel, 0));
	if (thing > 0 && hit.z / hit.w <= thing * 1.0005)
		return 0;

	// How much ground a pixel covers, from the ray beside it, so that the horizon breaks no lines.
	const float away = g_Frame.IsOrthographic ? 1 : distance + g_Frame.Near;
	const float wide = 2 * g_Frame.ViewScale.y * g_Frame.PixelSize.y * away;
	const float2 toSide = normalize(way.xz + float2(1e-6, 0));
	const float lengthened = wide / abs(way.y); // Along the way the eye looks; across it a pixel stays as wide as it is.
	const float2 along = toSide * lengthened, across = toSide.yx * wide;
	const float2 covers = max(sqrt(along * along + across * across), 1e-7);

	// Each ten times as far apart as the one before, from the finest that can be told apart.
	const float level = max(floor(log10(max(max(covers.x, covers.y) * 6 / g_Push.GridStep, 1))), 0);
	const float step = g_Push.GridStep * pow(10, level);
	const float fine = GridOver(ground.xz, covers, step), coarse = GridOver(ground.xz, covers, step * 10);
	const float coarsest = GridOver(ground.xz, covers, step * 100);
	float4 color = float4(g_Push.GridColor.rgb, max(fine * 0.35, max(coarse * 0.7, coarsest)) * g_Push.GridColor.a);
	// The world's axes: the one along X is where Z is nothing.
	const float x = LineOver(ground.z, covers.y, 1.6), z = LineOver(ground.x, covers.x, 1.6);
	color = lerp(color, float4(g_Push.AxisX.rgb, 0.9), x);
	color = lerp(color, float4(g_Push.AxisZ.rgb, 0.9), z);
	color.a *= saturate(abs(way.y) * 12); // Into the distance it goes out.
	return color;
}

// The main line's own colour, and opposite of that the one that goes around it.
float3 MainOutlineAt(float2 pixel)
{
	const float2 away = pixel - g_Push.OutlineMiddle;
	const float turn = atan2(away.y, away.x + 1e-4) - g_Push.OutlineTurn * 2 * Pi;
	const float share = 0.5 + 0.5 * cos(turn);
	return lerp(g_Push.MainOutline.rgb, g_Push.OutlineRun, share * share * (3 - 2 * share));
}

// How much of what lies around a pixel belongs to the main thing: that is light which falls beyond its line.
float GlowAt(int2 pixel)
{
	float sum = 0, all = 0;
	[loop] for (int ring = 1; ring <= 3; ring++)
		[loop] for (int i = 0; i < 8; i++)
		{
			float2 way;
			sincos((i + ring * 0.33) * Pi / 4, way.y, way.x);
			const int2 at = pixel + (int2)round(way * (g_Push.GlowWidth * ring / 3));
			const float2 mask = g_Mask.Load(int3(clamp(at, 0, (int2)g_Frame.ScreenSize - 1), 0));
			const float weight = 4 - ring;
			sum += mask.r > 0.75 ? weight * lerp(0.35, 1, mask.g) : 0;
			all += weight;
		}
	return sum / all;
}

float4 Outline(int2 pixel)
{
	const float width = g_Push.OutlineWidth;
	const int reach = (int)ceil(width);
	const float own = g_Mask.Load(int3(pixel, 0)).r;
	float main = 0, others = 0, seen = 0;
	[loop] for (int y = -reach; y <= reach; y++)
		[loop] for (int x = -reach; x <= reach; x++)
		{
			const float2 mask = g_Mask.Load(int3(clamp(pixel + int2(x, y), 0, (int2)g_Frame.ScreenSize - 1), 0));
			const float cover = saturate(width + 0.5 - length(float2(x, y)));
			if (mask.r <= own || cover <= 0)
				continue;
			if (mask.r > 0.75)
				main = max(main, cover);
			else
				others = max(others, cover);
			seen = max(seen, mask.g);
		}
	const float cover = max(main, others);
	const float3 around = MainOutlineAt(pixel);
	const float4 color = main > 0 ? float4(around, g_Push.MainOutline.a) : g_Push.Outline;
	const float strength = color.a * cover * lerp(0.35, 1, seen);
	const float glow = g_Push.GlowWidth > 0 && own <= 0 ? GlowAt(pixel) * g_Push.Glow : 0;
	const float all = 1 - (1 - strength) * (1 - glow);
	return float4(lerp(around, color.rgb, strength / max(all, 1e-6)), all);
}

float4 OverlayPixel(ScreenVertex input) : SV_Target
{
	float4 color = g_Push.GridStep > 0 ? GroundGrid(input.Position.xy) : 0;
	const float4 outline = g_Push.OutlineWidth > 0 ? Outline(int2(input.Position.xy)) : 0;
	color.rgb = lerp(color.rgb, outline.rgb, color.a > 0 ? outline.a : 1);
	color.a = 1 - (1 - color.a) * (1 - outline.a);
	return float4(g_Push.IsTargetSrgb ? FromSrgb(color.rgb) : color.rgb, color.a);
}

// --- lines and faces in the world ---

// Both mostly lie on what they are about, so that is not yet in front of them.
float SeenAt(float2 pixel, float depth, float behind)
{
	const float thing = g_Depth.Load(int3(pixel, 0));
	return thing == 0 || depth >= thing * 0.998 ? 1 : behind;
}

StructuredBuffer<OverlayLine> g_Lines : register(t1, space0);

struct LineCorner
{
	float4 Position : SV_Position;
	noperspective float Side : SIDE; // Pixels from the middle of the line.
	noperspective float Depth : DEPTH;
	nointerpolation uint Number : NUMBER;
};

LineCorner LineVertex(uint vertex : SV_VertexID)
{
	const OverlayLine data = g_Lines[vertex / 6];
	const uint corner = vertex % 6; // 0 1 2, 2 1 3: the even ones at the beginning of the line.
	const uint place = corner < 3 ? corner : corner == 3 ? 2 : corner == 4 ? 1 : 3;
	float4 from = mul(g_Frame.ClipFromWorld, float4(data.From, 1)), to = mul(g_Frame.ClipFromWorld, float4(data.To, 1));
	LineCorner output;
	output.Side = 0;
	output.Depth = 0;
	output.Number = vertex / 6;
	output.Position = float4(0, 0, 0, 1);
	// What is behind the eye has no place in the picture, so the line is cut off just before it.
	const float nearFrom = from.w - from.z, nearTo = to.w - to.z;
	if (nearFrom <= 0 && nearTo <= 0)
		return output;
	const float4 way = to - from;
	if (nearFrom < 0)
		from += way * (nearFrom / (nearFrom - nearTo));
	if (nearTo < 0)
		to -= way * (nearTo / (nearTo - nearFrom));
	from /= from.w;
	to /= to.w;

	const float2 toPixels = 0.5 / g_Frame.PixelSize;
	const float2 along = (to.xy - from.xy) * toPixels;
	const float size = length(along);
	const float2 forward = size > 1e-4 ? along / size : float2(1, 0), side = float2(-forward.y, forward.x);
	const float reach = 0.5 * data.Width + 1; // A pixel more, for a soft edge.
	const bool isEnd = place >= 2;
	output.Side = (place & 1) ? reach : -reach;
	// Longer by half its width, so that lines which meet leave no notch.
	const float2 away = side * output.Side + forward * (isEnd ? 0.5 : -0.5) * data.Width;
	const float4 end = isEnd ? to : from;
	// The depth goes its own way: a view without perspective ends at the farthest thing, but lines go on behind that.
	output.Depth = end.z;
	output.Position = float4(end.xy + away / toPixels, 0.5, 1);
	return output;
}

float4 LinePixel(LineCorner input) : SV_Target
{
	const OverlayLine data = g_Lines[input.Number];
	const float cover = saturate(0.5 * data.Width + 0.5 - abs(input.Side));
	return float4(g_Push.IsTargetSrgb ? FromSrgb(data.Color.rgb) : data.Color.rgb,
		data.Color.a * cover * SeenAt(input.Position.xy, input.Depth, data.Behind));
}

StructuredBuffer<OverlayFace> g_Faces : register(t1, space0);

struct FaceCorner
{
	float4 Position : SV_Position;
	float2 Depth : DEPTH; // To be divided in each pixel, because a corner can lie behind the eye.
	nointerpolation uint Number : NUMBER;
};

FaceCorner FaceVertex(uint vertex : SV_VertexID)
{
	const uint corners[6] = {0, 1, 2, 0, 2, 3};
	const float4 at = mul(g_Frame.ClipFromWorld, float4(g_Faces[vertex / 6].Corners[corners[vertex % 6]].xyz, 1));
	FaceCorner output;
	output.Position = float4(at.xy, at.w * 0.5, at.w); // As with lines, nothing is too far away to be drawn.
	output.Depth = at.zw;
	output.Number = vertex / 6;
	return output;
}

float4 FacePixel(FaceCorner input) : SV_Target
{
	const OverlayFace data = g_Faces[input.Number];
	return float4(g_Push.IsTargetSrgb ? FromSrgb(data.Color.rgb) : data.Color.rgb,
		data.Color.a * SeenAt(input.Position.xy, input.Depth.x / input.Depth.y, data.Corners[0].w));
}
