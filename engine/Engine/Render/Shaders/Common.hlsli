#pragma once
#include "SharedTypes.hlsli"

static const float Pi = 3.14159265;

// Lies over the whole screen: a triangle twice as large.
struct ScreenVertex
{
	float4 Position : SV_Position;
	float2 Uv : TEXCOORD0;
};

float Square(float value)
{
	return value * value;
}

float Luminance(float3 color)
{
	return dot(color, float3(0.2126, 0.7152, 0.0722));
}

float3 FromSrgb(float3 color)
{
	return select(color <= 0.04045, color / 12.92, pow(max((color + 0.055) / 1.055, 0), 2.4));
}

float3 ToSrgb(float3 color)
{
	return select(color <= 0.0031308, color * 12.92, 1.055 * pow(max(color, 0), 1 / 2.4) - 0.055);
}

// A direction as two numbers: the sphere folded open into a square.
float2 PackNormal(float3 normal)
{
	normal /= abs(normal.x) + abs(normal.y) + abs(normal.z);
	const float2 folded = (1 - abs(normal.yx)) * select(normal.xy >= 0, 1.0, -1.0);
	return normal.z >= 0 ? normal.xy : folded;
}

float3 UnpackNormal(float2 packed)
{
	float3 normal = float3(packed, 1 - abs(packed.x) - abs(packed.y));
	const float under = saturate(-normal.z);
	normal.xy += select(normal.xy >= 0, -under, under);
	return normalize(normal);
}

// Two directions that stand upright on this one and each other (Duff et al. 2017).
void MakeBasis(float3 normal, out float3 right, out float3 up)
{
	const float side = normal.z >= 0 ? 1.0 : -1.0;
	const float a = -1 / (side + normal.z);
	const float b = normal.x * normal.y * a;
	right = float3(1 + side * normal.x * normal.x * a, side * b, -side * normal.x);
	up = float3(b, side + normal.y * normal.y * a, -normal.y);
}

// Points spread evenly over a square (Hammersley).
float2 SpreadPoint(uint index, uint count)
{
	return float2((index + 0.5) / count, reversebits(index) * 2.3283064365386963e-10);
}

// A direction around +Z as GGX spreads its microfacets.
float3 SampleGgx(float2 at, float alpha)
{
	const float angle = 2 * Pi * at.x;
	const float cosine = sqrt((1 - at.y) / (1 + (alpha * alpha - 1) * at.y));
	const float sine = sqrt(saturate(1 - cosine * cosine));
	return float3(cos(angle) * sine, sin(angle) * sine, cosine);
}

float DistributeGgx(float nDotH, float alpha)
{
	const float squared = alpha * alpha;
	const float part = (nDotH * squared - nDotH) * nDotH + 1;
	return squared / (Pi * part * part);
}

// The part of the light that microfacets do not hide, already divided by 4 * nDotL * nDotV (Smith, height-correlated).
float VisibilityGgx(float nDotL, float nDotV, float alpha)
{
	const float squared = alpha * alpha;
	const float light = nDotV * sqrt((nDotL - squared * nDotL) * nDotL + squared);
	const float view = nDotL * sqrt((nDotV - squared * nDotV) * nDotV + squared);
	return 0.5 / max(light + view, 1e-7);
}
