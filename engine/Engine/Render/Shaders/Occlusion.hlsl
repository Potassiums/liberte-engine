// Ambient occlusion: how much of the sky each place sees between what is close to it. GTAO, after "Practical Real-Time
// Strategies for Accurate Indirect Occlusion" (Jimenez et al. 2016): in a few planes through the eye it finds the horizon to
// both sides and integrates what is open between them exactly.
#include "Common.hlsli"

ConstantBuffer<FrameConstants> g_Frame : register(b0, space0);
[[vk::push_constant]] ConstantBuffer<OcclusionPush> g_Push;

Texture2D<float> g_Depth : register(t0, space0);
Texture2D<float2> g_Normals : register(t1, space0);
Texture2D<float> g_Distances : register(t2, space0); // How far away along the view, with smaller and smaller pictures.
Texture2D<float> g_Noisy : register(t3, space0);
[[vk::image_format("r32f")]] RWTexture2D<float> g_DistancesOut : register(u0, space0);
[[vk::image_format("r8")]] RWTexture2D<float> g_Out : register(u1, space0);

static const float Nothing = 1e6; // The distance of the sky.

[numthreads(8, 8, 1)] void DistanceMain(uint3 at : SV_DispatchThreadID)
{
	const float depth = g_Depth.Load(int3(at.xy, 0));
	const float distance = g_Frame.IsOrthographic ? g_Frame.Near + (1 - depth) * (g_Frame.Far - g_Frame.Near)
												  : g_Frame.Near / max(depth, 1e-9);
	g_DistancesOut[at.xy] = depth <= 0 ? Nothing : min(distance, Nothing);
}

// Each smaller picture takes one of four pixels as it is, in a pattern that favours none (McGuire et al. 2012). An average
// would be a distance where nothing is.
[numthreads(8, 8, 1)] void ShrinkMain(uint3 at : SV_DispatchThreadID)
{
	uint2 size;
	uint levels;
	g_Distances.GetDimensions(g_Push.Mip - 1, size.x, size.y, levels);
	const uint2 from = min(at.xy * 2 + uint2(at.y & 1, at.x & 1), size - 1);
	g_DistancesOut[at.xy] = g_Distances.Load(int3(from, g_Push.Mip - 1));
}

// In view space with depth going forward: right, down, ahead. That is how the picture lies.
float3 PlaceAt(float2 pixel, float distance)
{
	const float2 clip = pixel * g_Frame.PixelSize * 2 - 1;
	return float3(clip * g_Frame.ViewScale * (g_Frame.IsOrthographic ? 1.0 : distance), distance);
}

float3 NormalAt(uint2 pixel)
{
	const float3 normal = mul((float3x3)g_Frame.ViewFromWorld, UnpackNormal(g_Normals.Load(int3(pixel, 0))));
	return float3(normal.x, -normal.y, -normal.z);
}

static const uint Planes = 3;
static const uint Steps = 6;

[numthreads(8, 8, 1)] void OcclusionMain(uint3 at : SV_DispatchThreadID)
{
	const float distance = g_Distances.Load(int3(at.xy, 0));
	if (distance >= Nothing || any(at.xy >= uint2(g_Frame.ScreenSize)))
	{
		g_Out[at.xy] = 1;
		return;
	}
	const float2 pixel = at.xy + 0.5;
	const float3 normal = NormalAt(at.xy);
	// A little toward the eye, so that a flat surface does not shade itself where numbers are not exact.
	const float3 place = PlaceAt(pixel, distance * 0.9995);
	const float3 toEye = g_Frame.IsOrthographic ? float3(0, 0, -1) : normalize(-place);

	const float metre = 0.5 * g_Frame.ScreenSize.y / (g_Frame.ViewScale.y * (g_Frame.IsOrthographic ? 1.0 : distance));
	const float reach = min(g_Push.Radius * metre, 0.4 * g_Frame.ScreenSize.y);
	if (reach < 1.5) // Smaller than what a pixel can show.
	{
		g_Out[at.xy] = 1;
		return;
	}
	// Of the radius, the outer part counts less and less, so that nothing appears or disappears at once.
	const float fadeFrom = g_Push.Radius * 0.4;

	// Sixteen neighbours take different planes and steps; the blur puts them together again.
	const float turn = (((at.x + at.y) & 3) * 4 + (at.x & 3)) / 16.0;
	const float shift = ((at.y - at.x) & 3) / 4.0;

	float open = 0;
	for (uint plane = 0; plane < Planes; plane++)
	{
		const float angle = (plane + turn) * Pi / Planes;
		const float2 along = float2(cos(angle), sin(angle));
		const float3 direction = float3(along, 0);
		const float3 flat = direction - dot(direction, toEye) * toEye;
		const float3 axis = normalize(cross(flat, toEye));
		const float3 projected = normal - axis * dot(normal, axis);
		const float size = max(length(projected), 1e-5);
		const float side = sign(dot(flat, projected));
		const float tilt = side * acos(clamp(dot(projected, toEye) / size, -1.0, 1.0));

		// The cosines of the horizons; to begin with, those of the surface itself.
		float2 horizon = float2(cos(tilt - Pi / 2), cos(tilt + Pi / 2));
		const float2 lowest = horizon;
		for (uint i = 0; i < Steps; i++)
		{
			const float part = (i + shift) / Steps;
			const float2 step = round(along * max(part * part * reach, i + 1));
			const float mip = clamp(floor(log2(length(step))) - 3, 0, 4);
			for (uint half = 0; half < 2; half++)
			{
				const float2 there = pixel + (half == 0 ? -step : step);
				if (any(there < 0) || any(there >= g_Frame.ScreenSize))
					continue;
				// Of a smaller picture, the place that its pixel really was taken from.
				uint2 texel = min(uint2(there) >> uint(mip), (uint2(g_Frame.ScreenSize) >> uint(mip)) - 1);
				const float seen = g_Distances.Load(int3(texel, mip));
				for (uint finer = uint(mip); finer > 0; finer--)
					texel = texel * 2 + uint2(texel.y & 1, texel.x & 1);
				const float3 found = PlaceAt(texel + 0.5, seen) - place;
				const float away = length(found);
				const float weight = saturate((g_Push.Radius - away) / (g_Push.Radius - fadeFrom));
				const float cosine = lerp(lowest[half], dot(found, toEye) / max(away, 1e-5), weight);
				horizon[half] = max(horizon[half], cosine);
			}
		}
		// horizon.x lies against the plane's direction, horizon.y along it.
		const float first = tilt + max(-acos(clamp(horizon.x, -1.0, 1.0)) - tilt, -Pi / 2);
		const float second = tilt + min(acos(clamp(horizon.y, -1.0, 1.0)) - tilt, Pi / 2);
		const float cosTilt = cos(tilt), sinTilt = sin(tilt);
		open += size * 0.25 *
				((cosTilt + 2 * first * sinTilt - cos(2 * first - tilt)) +
					(cosTilt + 2 * second * sinTilt - cos(2 * second - tilt)));
	}
	g_Out[at.xy] = saturate(open / Planes);
}

// The average of the sixteen different neighbours each pixel has, but only of those on the same surface.
[numthreads(8, 8, 1)] void BlurMain(uint3 at : SV_DispatchThreadID)
{
	const float distance = g_Distances.Load(int3(at.xy, 0));
	if (distance >= Nothing)
	{
		g_Out[at.xy] = 1;
		return;
	}
	const float3 normal = NormalAt(at.xy);
	const float3 place = PlaceAt(at.xy + 0.5, distance);
	const float nearby = 0.02 * distance; // How far from the surface's plane still counts as the same.
	float sum = 0, weights = 0;
	for (int y = -2; y <= 2; y++)
		for (int x = -2; x <= 2; x++)
		{
			const int2 there = int2(at.xy) + int2(x, y);
			if (any(there < 0) || any(there >= int2(g_Frame.ScreenSize)))
				continue;
			// The outermost count half: together that is four by four.
			float weight = (abs(x) == 2 ? 0.5 : 1.0) * (abs(y) == 2 ? 0.5 : 1.0);
			const float3 other = PlaceAt(there + 0.5, g_Distances.Load(int3(there, 0)));
			weight *= saturate(1 - abs(dot(other - place, normal)) / nearby);
			weight *= pow(saturate(dot(normal, NormalAt(there))), 8);
			sum += weight * g_Noisy.Load(int3(there, 0));
			weights += weight;
		}
	g_Out[at.xy] = weights > 0 ? sum / weights : g_Noisy.Load(int3(at.xy, 0));
}
