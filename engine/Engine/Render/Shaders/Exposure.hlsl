// How bright the picture should be: from a count of how many pixels are how bright.
#include "Common.hlsli"

[[vk::push_constant]] ConstantBuffer<ExposurePush> g_Push;
Texture2D<float4> g_Light : register(t0, space0);
RWStructuredBuffer<ExposureState> g_State : register(u0, space0);
RWStructuredBuffer<uint> g_Counts : register(u1, space0);

static const float Darkest = -16; // The first step, as a power of two; eight steps for each doubling.
static const uint StepCount = 256;

// Before anything is drawn: the picture takes what the last one ended with.
[numthreads(1, 1, 1)] void BeginMain()
{
	if (!g_Push.IsAutomatic)
		g_State[0].Current = g_Push.Compensation;
	g_State[0].Used = clamp(g_State[0].Current, 1e-9, 1e9);
	for (uint i = 0; i < StepCount; i++)
		g_Counts[i] = 0;
}

[numthreads(8, 8, 1)] void CountMain(uint3 at : SV_DispatchThreadID)
{
	if (any(at.xy >= g_Push.Size))
		return;
	const float light = Luminance(g_Light.Load(int3(at.xy, 0)).rgb) / g_State[0].Used;
	const float step = (log2(max(light, 1e-9)) - Darkest) * 8;
	InterlockedAdd(g_Counts[uint(clamp(step, 0, StepCount - 1))], 1);
}

[numthreads(1, 1, 1)] void ChooseMain()
{
	// The darkest half does not count, nor the brightest twentieth: neither a night around a lit house nor a lamp in the
	// picture should decide.
	uint all = 0;
	uint i;
	for (i = 0; i < StepCount; i++)
		all += g_Counts[i];
	const float from = all * 0.5, to = all * 0.95;
	float seen = 0, sum = 0, weights = 0;
	for (i = 0; i < StepCount; i++)
	{
		const float count = g_Counts[i];
		const float counted = max(min(seen + count, to) - max(seen, from), 0);
		seen += count;
		sum += counted * (Darkest + (i + 0.5) / 8);
		weights += counted;
	}
	const float average = exp2(sum / max(weights, 1));
	const float wanted = clamp(0.18 / average, g_Push.Darkest, g_Push.Brightest) * g_Push.Compensation;
	// Doublings take the same time each, as for an eye.
	const float before = max(g_State[0].Current, 1e-9);
	g_State[0].Current = exp2(lerp(log2(before), log2(wanted), g_Push.Adaptation));
}
