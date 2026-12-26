// Draws the interface of a game: areas with round corners, pictures, shadows and letters, over the finished picture.
// Colours are mixed in the screen's numbers and not as light, as in every other program that draws such things: half of
// black over white is what people take for the middle, and letters are as thick as their font says.
#include "Common.hlsli"

[[vk::push_constant]] ConstantBuffer<InterfacePush> g_Push;
StructuredBuffer<InterfaceItem> g_Items : register(t1, space0);
StructuredBuffer<FrameData> g_Frames : register(t2, space0);
StructuredBuffer<InterfaceClip> g_Clips : register(t3, space0);
StructuredBuffer<uint> g_Letters : register(t4, space0); // A byte for each of their pixels.
SamplerState g_Samplers[SamplerCount] : register(s0, space0);
[[vk::binding(0, 1)]] Texture2D g_Textures[] : register(t0, space1);
#include "Frames.hlsli"

struct ItemCorner
{
	float4 Position : SV_Position;
	nointerpolation uint Index : ITEM;
};

// How something lies on the picture, the other way round: from pixels to its units.
struct Back
{
	float2 X; // How far one pixel to the right goes in its units,
	float2 Y; // and one down.

	float2 Units(float2 pixels)
	{
		return X * pixels.x + Y * pixels.y;
	}
	// A distance that grows along `direction` in units: in pixels.
	float Pixels(float distance, float2 direction)
	{
		return distance / max(length(float2(dot(X, direction), dot(Y, direction))), 1e-9);
	}
};

Back BackFrom(float2 x, float2 y)
{
	const float area = x.x * y.y - x.y * y.x, scale = abs(area) < 1e-12 ? 0 : 1 / area;
	Back back;
	back.X = float2(y.y, -x.y) * scale;
	back.Y = float2(-y.x, x.x) * scale;
	return back;
}

ItemCorner ItemVertex(uint vertex : SV_VertexID)
{
	const uint index = vertex / 6, corner = vertex % 6;
	const InterfaceItem item = g_Items[index];
	const float2 at = float2(0x32u >> corner & 1, 0x2cu >> corner & 1); // Two triangles.
	// A pixel more on every side, for soft edges.
	const float2 more = 1 / max(float2(length(item.X), length(item.Y)), 1e-6) + item.Softness * 1.5 + item.BorderOut;
	const float2 units = lerp(-more, item.Size + more, at);
	const float2 pixels = item.At + item.X * units.x + item.Y * units.y;
	ItemCorner output;
	output.Position = float4(pixels * g_Push.PixelSize * float2(2, -2) + float2(-1, 1), 0, 1);
	output.Index = index;
	return output;
}

float4 Unhalf(uint2 color)
{
	return float4(f16tof32(color.x), f16tof32(color.x >> 16), f16tof32(color.y), f16tof32(color.y >> 16));
}

// How far a place is outside of a rectangle with round corners, in its units; less than 0: inside. `direction`: to where
// that grows.
float Outside(float2 at, float2 size, float radius, out float2 direction)
{
	const float2 half = size * 0.5, side = select(at < half, -1.0, 1.0);
	radius = min(radius, min(half.x, half.y));
	const float2 beyond = abs(at - half) - (half - radius);
	if (beyond.x > 0 && beyond.y > 0)
	{
		direction = normalize(beyond) * side;
		return length(beyond) - radius;
	}
	direction = beyond.x > beyond.y ? float2(side.x, 0) : float2(0, side.y);
	return max(beyond.x, beyond.y) - radius;
}

// Of the same rectangle with its edge moved outward: round corners stay round, and others stay sharp.
float RadiusMoved(float radius, float by)
{
	return radius > 0 ? max(radius + by, 0) : 0;
}

// How much of a pixel lies inside.
float Cover(Back back, float2 at, float2 size, float radius)
{
	float2 direction;
	const float outside = Outside(at, size, radius, direction);
	return saturate(0.5 - back.Pixels(outside, direction));
}

float CoverOfPart(Back back, InterfaceItem item, float2 at)
{
	if (item.Part >= 1)
		return 1;
	const uint from = item.Flags >> ItemPartShift & 0xf;
	if (from == 4) // Around the middle, from the top.
	{
		const float2 away = at - item.Size * 0.5;
		const float angle = item.Part * 2 * Pi;
		const float2 last = float2(-cos(angle), -sin(angle)); // From where it ends back to what is seen.
		const float first = back.Pixels(away.x, float2(1, 0)), second = back.Pixels(dot(away, last), last);
		return saturate(0.5 + (item.Part <= 0.5 ? min(first, second) : max(first, second)));
	}
	const float2 along = from < 2 ? float2(1, 0) : float2(0, 1);
	const float length = dot(item.Size, along), place = dot(at, along);
	const float left = item.Part * length - (from % 2 == 0 ? place : length - place);
	return saturate(0.5 + back.Pixels(left, along));
}

// The part of a bell curve that lies to the left of a place, within 0.0005 (Abramowitz and Stegun 7.1.27).
float2 Bell(float2 at, float width)
{
	const float2 x = abs(at) / (width * sqrt(2.0));
	const float2 one = 1 + x * (0.278393 + x * (0.230389 + x * (0.000972 + x * 0.078108)));
	const float2 two = one * one;
	return 0.5 + 0.5 * sign(at) * (1 - 1 / (two * two));
}

// A rectangle with round corners as it looks out of focus: exactly along each row, and those that count added up.
float Blurred(float2 at, float2 size, float radius, float width)
{
	const float2 half = size * 0.5, away = at - half;
	radius = min(radius, min(half.x, half.y));
	const float first = clamp(away.y - 3 * width, -half.y, half.y), last = clamp(away.y + 3 * width, -half.y, half.y);
	const uint count = radius > 0 ? 10 : 1;
	const float step = (last - first) / count;
	float sum = 0;
	for (uint i = 0; i < count; i++)
	{
		const float begin = first + step * i;
		const float inCorner = max(abs(begin + step * 0.5) - (half.y - radius), 0);
		const float reach = half.x - radius + sqrt(max(radius * radius - inCorner * inCorner, 0));
		const float2 across = Bell(away.x + float2(reach, -reach), width);
		const float2 down = Bell(float2(begin + step, begin) - away.y, width);
		sum += (across.x - across.y) * (down.x - down.y);
	}
	return sum;
}

float LetterPixel(InterfaceItem item, int2 at)
{
	const int2 size = (int2)item.Size;
	if (any(at < 0) || any(at >= size))
		return 0;
	const uint byte = item.Frame + at.y * size.x + at.x;
	return (g_Letters[byte >> 2] >> (byte & 3) * 8 & 0xff) / 255.0;
}

float CoverOfLetter(InterfaceItem item, float2 at)
{
	if (!(item.Flags & ItemIsSmooth))
		return LetterPixel(item, (int2)floor(at));
	const float2 first = floor(at - 0.5), share = at - 0.5 - first;
	const int2 corner = (int2)first;
	return lerp(lerp(LetterPixel(item, corner), LetterPixel(item, corner + int2(1, 0)), share.x),
		lerp(LetterPixel(item, corner + int2(0, 1)), LetterPixel(item, corner + int2(1, 1)), share.x), share.y);
}

float4 PictureAt(InterfaceItem item, Back back, float2 at, out bool isMissing)
{
	const FrameData frame = g_Frames[item.Frame];
	const float2 size = Unpack(frame.Size);
	isMissing = frame.Flags & FrameIsMissing;
	at = clamp(at / item.Size, 0, 1);
	float2 speed = size;
	if (item.Flags & ItemIsTiled)
	{
		at = fmod(at * item.Extent, size);
		speed = item.Extent;
	}
	else if (item.Flags & ItemIsSliced)
	{
		const float2 first = Unpack(frame.Border.x), last = Unpack(frame.Border.y);
		const float2 x = Slice(at.x * item.Extent.x, item.Extent.x, size.x, first.x, last.x);
		const float2 y = Slice(at.y * item.Extent.y, item.Extent.y, size.y, first.y, last.y);
		at = float2(x.x, y.x);
		speed = float2(x.y, y.y) * item.Extent;
	}
	else
		at *= size;
	const float4 color = SampleFrame(frame, at, back.X / item.Size * speed, back.Y / item.Size * speed);
	return float4(color.rgb / max(color.a, 1e-5), color.a);
}

float Noise(float2 pixel) // From -0.5 to 0.5 of the smallest step that a screen has.
{
	return g_Push.Dither ? (frac(52.9829189 * frac(dot(floor(pixel), float2(0.06711056, 0.00583715)))) - 0.5) / 255 : 0;
}

float4 ColorOf(InterfaceItem item, Back back, float2 at, float2 pixel)
{
	float4 color = Unhalf(item.Color);
	const uint gradient = item.Flags >> ItemGradientShift & 0xf;
	if (gradient != 0)
	{
		const float2 share = saturate(at / item.Size);
		const float along = gradient == 1 ? share.y : gradient == 2 ? share.x : saturate(length(share * 2 - 1));
		color = lerp(color, Unhalf(item.SecondColor), along);
		color.rgb += Noise(pixel);
	}
	if (item.Flags & ItemHasPicture)
	{
		bool isMissing;
		const float4 picture = PictureAt(item, back, at, isMissing);
		color = float4(ToSrgb(FromSrgb(color.rgb) * picture.rgb), color.a * picture.a);
		if (isMissing)
			color = float4(select((uint(pixel.x) / 8 + uint(pixel.y) / 8) % 2 == 0, float3(1, 0, 1), 0.1), 1);
	}
	return saturate(color);
}

float4 ItemPixel(ItemCorner input) : SV_Target
{
	const InterfaceItem item = g_Items[input.Index];
	const Back back = BackFrom(item.X, item.Y);
	const float2 pixel = input.Position.xy, at = back.Units(pixel - item.At);
	float cover = 1;
	for (int clip = item.Clip; clip >= 0; clip = g_Clips[clip].Next)
	{
		const InterfaceClip data = g_Clips[clip];
		const Back clipBack = BackFrom(data.X, data.Y);
		cover *= Cover(clipBack, clipBack.Units(pixel - data.At), data.Size, data.Radius);
	}

	float4 color;
	if (item.Flags & ItemIsLetter)
	{
		color = saturate(Unhalf(item.Color));
		cover *= CoverOfLetter(item, at);
	}
	else if (item.Flags & ItemIsShadow)
	{
		const float finest = 0.4 * max(length(back.X), length(back.Y)); // Of a pixel: sharper is only jagged.
		color = saturate(Unhalf(item.Color));
		color.a *= Blurred(at, item.Size, item.Radius, max(item.Softness * 0.5, finest));
		color.a = saturate(color.a + (color.a > 0 ? Noise(pixel) : 0));
		// Not below what throws it, which may be half see-through; but under its soft edge.
		float2 direction;
		const float outside = Outside(at + item.Extent - item.Border, item.Size - item.Border * 2,
			RadiusMoved(item.Radius, -item.Border), direction);
		cover *= saturate(1.5 + back.Pixels(outside, direction));
	}
	else if (item.Flags & ItemIsInnerShadow)
	{
		const float finest = 0.4 * max(length(back.X), length(back.Y));
		color = saturate(Unhalf(item.Color));
		color.a *= 1 - Blurred(at - item.Extent, item.Size, item.Radius, max(item.Softness * 0.5, finest));
		color.a = saturate(color.a + (color.a > 0 ? Noise(pixel) : 0));
		cover *= Cover(back, at, item.Size, item.Radius) * CoverOfPart(back, item, at);
	}
	else
	{
		color = ColorOf(item, back, at, pixel);
		const float around = item.BorderOut;
		cover *= Cover(back, at + around, item.Size + around * 2, RadiusMoved(item.Radius, around)) * CoverOfPart(back, item, at);
		if (item.Border > 0)
		{
			const float4 border = saturate(Unhalf(item.BorderColor));
			const float within = item.Border - around;
			const float inside =
				Cover(back, at - within, item.Size - within * 2, max(item.Radius - within, 0));
			if (around > 0) // The area ends below the border, a little beyond its own edge, or a gap would show there.
			{
				float2 direction;
				color.a *= saturate(1 - back.Pixels(Outside(at, item.Size, item.Radius, direction), direction));
			}
			const float over = border.a * (1 - inside), under = color.a * (1 - over);
			color = float4((border.rgb * over + color.rgb * under) / max(over + under, 1e-5), over + under);
		}
	}
	color.a *= cover;
	if (color.a <= 0)
		discard;
	return float4(g_Push.IsTargetSrgb ? FromSrgb(color.rgb) : color.rgb, color.a);
}
