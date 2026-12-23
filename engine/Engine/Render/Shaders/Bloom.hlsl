// The glow around bright things: the picture is made smaller and smaller, and put together again from the smallest up, after
// "Next Generation Post Processing in Call of Duty: Advanced Warfare" (Jimenez 2014).
#include "Common.hlsli"

[[vk::push_constant]] ConstantBuffer<BloomPush> g_Push;
Texture2D<float4> g_Source : register(t0, space0);
Texture2D<float4> g_Finer : register(t1, space0);
SamplerState g_Smooth : register(s0, space0);
[[vk::image_format("rgba16f")]] RWTexture2D<float4> g_Out : register(u0, space0);

float3 Read(float2 uv, float x, float y)
{
	return g_Source.SampleLevel(g_Smooth, uv + float2(x, y) * g_Push.SourcePixel, 0).rgb;
}

// A single very bright pixel would flicker as a large spot when things move: at first each group counts less the brighter it
// is.
float WeightOf(float3 color)
{
	return g_Push.IsFirst ? 1 / (1 + Luminance(color)) : 1.0;
}

[numthreads(8, 8, 1)] void DownMain(uint3 at : SV_DispatchThreadID)
{
	if (any(at.xy >= g_Push.TargetSize))
		return;
	const float2 uv = (at.xy + 0.5) / g_Push.TargetSize;
	const float3 a = Read(uv, -2, -2), b = Read(uv, 0, -2), c = Read(uv, 2, -2);
	const float3 d = Read(uv, -2, 0), e = Read(uv, 0, 0), f = Read(uv, 2, 0);
	const float3 g = Read(uv, -2, 2), h = Read(uv, 0, 2), i = Read(uv, 2, 2);
	const float3 groups[5] = {(Read(uv, -1, -1) + Read(uv, 1, -1) + Read(uv, -1, 1) + Read(uv, 1, 1)) / 4,
		(a + b + d + e) / 4, (b + c + e + f) / 4, (d + e + g + h) / 4, (e + f + h + i) / 4};
	float3 sum = 0;
	float weights = 0;
	for (uint group = 0; group < 5; group++)
	{
		const float weight = (group == 0 ? 0.5 : 0.125) * WeightOf(groups[group]);
		sum += groups[group] * weight;
		weights += weight;
	}
	g_Out[at.xy] = float4(sum / weights, 1);
}

// The smaller picture, blurred, mixed into the next larger one.
[numthreads(8, 8, 1)] void UpMain(uint3 at : SV_DispatchThreadID)
{
	if (any(at.xy >= g_Push.TargetSize))
		return;
	const float2 uv = (at.xy + 0.5) / g_Push.TargetSize;
	const float3 corners = Read(uv, -1, -1) + Read(uv, 1, -1) + Read(uv, -1, 1) + Read(uv, 1, 1);
	const float3 sides = Read(uv, 0, -1) + Read(uv, -1, 0) + Read(uv, 1, 0) + Read(uv, 0, 1);
	const float3 blurred = (corners + sides * 2 + Read(uv, 0, 0) * 4) / 16;
	g_Out[at.xy] = float4(lerp(g_Finer.Load(int3(at.xy, 0)).rgb, blurred, g_Push.Spread), 1);
}
