#pragma once
// Reads the tables of the air that Atmosphere.hlsl makes.
#include "Air.hlsli"
#include "Common.hlsli"

static const float2 ThroughSize = float2(256, 64);
static const float ScatteredSize = 32;

float2 MiddleOfTexels(float2 uv, float2 size)
{
	return (saturate(uv) * (size - 1) + 0.5) / size;
}

// How much light comes through the air to a height, from a direction whose sine of height is `up`; none from below the
// horizon. The table is laid out as by Bruneton and Neyret 2008.
float3 LightThrough(Texture2D<float4> table, SamplerState smooth, float height, float up)
{
	const float radius = GroundRadius + clamp(height, 0, AirRadius - GroundRadius - 0.01);
	const float horizon = UpOfHorizon(radius), level = -horizon * radius;
	const float risen = smoothstep(horizon - 0.0047, horizon + 0.0047, up); // The sun is no point.
	const float shortest = AirRadius - radius;
	const float2 uv = float2((WayToTop(radius, max(up, horizon)) - shortest) / (level + LongestWay - shortest),
		level / LongestWay);
	return table.SampleLevel(smooth, MiddleOfTexels(uv, ThroughSize), 0).rgb * risen;
}

// What was scattered twice and more often. In logarithms, because it falls a thousandfold within a few texels at dusk.
float3 LightScattered(Texture2D<float4> table, SamplerState smooth, float height, float up)
{
	const float2 uv =
		float2(0.5 + sqrt(abs(up)) * (up < 0 ? -0.5 : 0.5), sqrt(saturate(height / (AirRadius - GroundRadius))));
	return exp2(table.SampleLevel(smooth, MiddleOfTexels(uv, ScatteredSize), 0).rgb);
}

// Runs softly up to the brightest there may be and keeps its hue. Half by the strongest colour, or deep reds would run to
// pink on a screen.
float3 Soften(float3 light, float brightest)
{
	const float strength = max(0.5 * Luminance(light) + 0.5 * max(light.r, max(light.g, light.b)), 1e-9);
	return light * (brightest * (1 - exp(-strength / brightest)) / strength);
}

// The sky all round: across by the way from the sun around the vertical, up by the root of the height.
float2 PlaceAround(float3 direction, float sunTurn)
{
	const float turn = atan2(direction.x, direction.z) - sunTurn;
	return float2(turn / (2 * Pi) + 0.5, sqrt(asin(saturate(SeenHeight(direction.y))) / (Pi / 2)));
}
