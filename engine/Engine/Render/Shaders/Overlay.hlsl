// What an editor shows over a finished picture: a grid on the ground, and lines around what is selected.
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
	const float4 color = main > 0 ? g_Push.MainOutline : g_Push.Outline;
	return float4(color.rgb, color.a * cover * lerp(0.35, 1, seen));
}

float4 OverlayPixel(ScreenVertex input) : SV_Target
{
	float4 color = g_Push.GridStep > 0 ? GroundGrid(input.Position.xy) : 0;
	const float4 outline = g_Push.OutlineWidth > 0 ? Outline(int2(input.Position.xy)) : 0;
	color.rgb = lerp(color.rgb, outline.rgb, color.a > 0 ? outline.a : 1);
	color.a = 1 - (1 - color.a) * (1 - outline.a);
	return float4(g_Push.IsTargetSrgb ? FromSrgb(color.rgb) : color.rgb, color.a);
}
