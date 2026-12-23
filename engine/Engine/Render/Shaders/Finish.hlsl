// The last steps: from light to the colours of a screen, and smooth edges.
#include "Common.hlsli"

[[vk::push_constant]] ConstantBuffer<FinishPush> g_Push;
Texture2D<float4> g_Light : register(t0, space0);
Texture2D<float4> g_Glow : register(t1, space0);
StructuredBuffer<ExposureState> g_Exposure : register(t2, space0);
SamplerState g_Smooth : register(s0, space0);

ScreenVertex ScreenMain(uint index : SV_VertexID)
{
	ScreenVertex output;
	output.Uv = float2((index << 1) & 2, index & 2);
	output.Position = float4(output.Uv * float2(2, -2) + float2(-1, 1), 0, 1);
	return output;
}

float3 ToSrgb(float3 color)
{
	return select(color <= 0.0031308, color * 12.92, 1.055 * pow(max(color, 0), 1 / 2.4) - 0.055);
}

float3 FromSrgb(float3 color)
{
	return select(color <= 0.04045, color / 12.92, pow(max((color + 0.055) / 1.055, 0), 2.4));
}

// The film-like curve of ACES in the short form by Stephen Hill: soft highlights, deep shadows.
float3 Filmic(float3 color)
{
	const float3x3 into = {{0.59719, 0.35458, 0.04823}, {0.07600, 0.90834, 0.01566}, {0.02840, 0.13383, 0.83777}};
	const float3x3 back = {
		{1.60475, -0.53108, -0.07367}, {-0.10208, 1.10813, -0.00605}, {-0.00327, -0.07276, 1.07602}};
	color = mul(into, color / 0.6);
	color = (color * (color + 0.0245786) - 0.000090537) / (color * (0.983729 * color + 0.4329510) + 0.238081);
	return saturate(mul(back, color));
}

// Khronos' "PBR Neutral": colours stay what they are up to a point, and only what is brighter is pressed together.
float3 Neutral(float3 color)
{
	const float start = 0.8 - 0.04, desaturation = 0.15;
	const float least = min(color.r, min(color.g, color.b));
	color -= least < 0.08 ? least - 6.25 * least * least : 0.04;
	const float most = max(color.r, max(color.g, color.b));
	if (most < start)
		return color;
	const float rest = 1 - start;
	const float pressed = 1 - rest * rest / (most + rest - start);
	color *= pressed / most;
	const float mix = 1 - 1 / (desaturation * (most - pressed) + 1);
	return lerp(color, pressed, mix);
}

float4 TonePixel(ScreenVertex input) : SV_Target
{
	float3 color = g_Light.Load(int3(input.Position.xy, 0)).rgb;
	if (g_Push.Bloom > 0)
		color = lerp(color, g_Glow.SampleLevel(g_Smooth, input.Uv, 0).rgb, g_Push.Bloom);
	color *= g_Exposure[0].Current / g_Exposure[0].Used;
	if (g_Push.Tone == 0)
		color = Filmic(color);
	else if (g_Push.Tone == 1)
		color = Neutral(color);
	// Edges are looked for as they appear to an eye, so already in the screen's numbers.
	return float4(ToSrgb(saturate(color)), 1);
}

// --- smooth edges ---

// FXAA, after Timothy Lottes' version 3.11: finds along which way an edge runs and how far, and moves each pixel's sampling
// place across it by as much as a true edge would cover of it.
float3 SmoothEdge(float2 uv)
{
	const float2 texel = g_Push.PixelSize;
	const float3 color = g_Light.SampleLevel(g_Smooth, uv, 0).rgb;
#define BRIGHTNESS(x, y) dot(g_Light.SampleLevel(g_Smooth, uv + float2(x, y) * texel, 0).rgb, float3(0.299, 0.587, 0.114))
	const float middle = dot(color, float3(0.299, 0.587, 0.114));
	const float north = BRIGHTNESS(0, -1), south = BRIGHTNESS(0, 1), west = BRIGHTNESS(-1, 0), east = BRIGHTNESS(1, 0);
	const float most = max(middle, max(max(north, south), max(west, east)));
	const float least = min(middle, min(min(north, south), min(west, east)));
	const float contrast = most - least;
	if (contrast < max(0.0312, most * 0.125))
		return color;

	const float northWest = BRIGHTNESS(-1, -1), northEast = BRIGHTNESS(1, -1);
	const float southWest = BRIGHTNESS(-1, 1), southEast = BRIGHTNESS(1, 1);
#undef BRIGHTNESS
	const float acrossRows = abs(northWest + southWest - 2 * west) + 2 * abs(north + south - 2 * middle) +
							 abs(northEast + southEast - 2 * east);
	const float acrossColumns = abs(northWest + northEast - 2 * north) + 2 * abs(west + east - 2 * middle) +
								abs(southWest + southEast - 2 * south);
	const bool isLevel = acrossRows >= acrossColumns;

	// Single pixels that stick out are softened as well.
	const float around = (2 * (north + south + west + east) + northWest + northEast + southWest + southEast) / 12;
	const float lone = smoothstep(0, 1, saturate(abs(around - middle) / contrast));
	const float softening = lone * lone * 0.75;

	// To which side the edge lies, and what is in between there.
	const float one = isLevel ? north : west, two = isLevel ? south : east;
	const float stepOne = abs(one - middle), stepTwo = abs(two - middle);
	const float across = (stepOne >= stepTwo ? -1.0 : 1.0) * (isLevel ? texel.y : texel.x);
	const float between = 0.5 * (middle + (stepOne >= stepTwo ? one : two));
	const float gradient = max(stepOne, stepTwo) * 0.25;

	// From there to both sides, until the edge ends.
	const float2 along = isLevel ? float2(texel.x, 0) : float2(0, texel.y);
	const float2 edge = uv + (isLevel ? float2(0, across * 0.5) : float2(across * 0.5, 0));
	static const float strides[12] = {1, 1, 1, 1, 1, 1.5, 2, 2, 2, 2, 4, 8};
	float2 ends[2] = {edge, edge};
	float found[2] = {0, 0};
	[unroll] for (uint side = 0; side < 2; side++)
	{
		const float way = side == 0 ? -1 : 1;
		[loop] for (uint i = 0; i < 12; i++)
		{
			ends[side] += along * way * strides[i];
			found[side] = dot(g_Light.SampleLevel(g_Smooth, ends[side], 0).rgb, float3(0.299, 0.587, 0.114)) - between;
			if (abs(found[side]) >= gradient)
				break;
		}
	}
	const float first = isLevel ? uv.x - ends[0].x : uv.y - ends[0].y;
	const float second = isLevel ? ends[1].x - uv.x : ends[1].y - uv.y;
	const bool isFirst = first < second;
	const bool isRightSide = (isFirst ? found[0] : found[1]) < 0 != middle - between < 0;
	const float shift = isRightSide ? 0.5 - min(first, second) / (first + second) : 0.0;
	const float offset = max(shift, softening) * across;
	return g_Light.SampleLevel(g_Smooth, uv + (isLevel ? float2(0, offset) : float2(offset, 0)), 0).rgb;
}

float4 Give(float3 color, float2 pixel)
{
	// A screen has only 256 steps: noise as small as one of them hides the borders between them in a sky.
	if (g_Push.Dither)
		color += (frac(52.9829189 * frac(dot(floor(pixel), float2(0.06711056, 0.00583715)))) - 0.5) / 255;
	return float4(g_Push.IsTargetSrgb ? FromSrgb(color) : color, 1);
}

float4 EdgePixel(ScreenVertex input) : SV_Target
{
	return Give(SmoothEdge(input.Uv), input.Position.xy);
}

float4 CopyPixel(ScreenVertex input) : SV_Target
{
	return Give(g_Light.Load(int3(input.Position.xy, 0)).rgb, input.Position.xy);
}
