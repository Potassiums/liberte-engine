// Makes from the picture of a sky what surfaces need of it: a cube, blurred cubes for rough reflections and one for matt
// surfaces, and the table of how much is reflected.
#include "Common.hlsli"

[[vk::push_constant]] ConstantBuffer<SkyPush> g_Push;

Texture2D<float4> g_Picture : register(t0, space0);
Texture2DArray<float4> g_Finer : register(t1, space0); // The next larger picture of the cube.
TextureCube<float4> g_Cube : register(t2, space0);
SamplerState g_Smooth : register(s0, space0);
[[vk::image_format("rgba16f")]] RWTexture2DArray<float4> g_Out : register(u0, space0);
[[vk::image_format("rg16f")]] RWTexture2D<float2> g_TableOut : register(u1, space0);

// The direction to a place on a side of a cube, in the order and orientation every graphics card uses.
float3 DirectionOf(uint3 at, uint size)
{
	const float2 uv = (at.xy + 0.5) / size * 2 - 1;
	switch (at.z)
	{
	case 0:
		return normalize(float3(1, -uv.y, -uv.x));
	case 1:
		return normalize(float3(-1, -uv.y, uv.x));
	case 2:
		return normalize(float3(uv.x, 1, uv.y));
	case 3:
		return normalize(float3(uv.x, -1, -uv.y));
	case 4:
		return normalize(float3(uv.x, -uv.y, 1));
	default:
		return normalize(float3(-uv.x, -uv.y, -1));
	}
}

// The middle of the picture is ahead (-Z), its right edge behind.
float2 PlaceInPicture(float3 direction)
{
	return float2(atan2(direction.x, -direction.z) / (2 * Pi) + 0.5, acos(clamp(direction.y, -1.0, 1.0)) / Pi);
}

[numthreads(8, 8, 1)] void CubeMain(uint3 at : SV_DispatchThreadID)
{
	float3 light = g_Push.Color;
	if (g_Push.HasPicture)
	{
		// Four by four places in each pixel: the picture may have more pixels than the cube.
		light = 0;
		for (uint i = 0; i < 16; i++)
		{
			const float2 inside = (float2(i % 4, i / 4) + 0.5) / 4 - 0.5;
			const float2 uv = (at.xy + 0.5 + inside) / g_Push.Size * 2 - 1;
			// Straight through the pixel's place, not its middle.
			const float3 middle = DirectionOf(at, g_Push.Size);
			const float3 right = DirectionOf(uint3(at.xy + uint2(1, 0), at.z), g_Push.Size) - middle;
			const float3 down = DirectionOf(uint3(at.xy + uint2(0, 1), at.z), g_Push.Size) - middle;
			light += g_Picture.SampleLevel(g_Smooth,
				PlaceInPicture(normalize(middle + right * inside.x + down * inside.y)), 0).rgb;
		}
		light /= 16;
	}
	g_Out[at] = float4(min(light, 60000), 1);
}

[numthreads(8, 8, 1)] void ShrinkMain(uint3 at : SV_DispatchThreadID)
{
	const int3 from = int3(at.xy * 2, at.z);
	g_Out[at] = (g_Finer.Load(int4(from, 0)) + g_Finer.Load(int4(from + int3(1, 0, 0), 0)) +
					g_Finer.Load(int4(from + int3(0, 1, 0), 0)) + g_Finer.Load(int4(from + int3(1, 1, 0), 0))) /
				4;
}

// What a surface of this roughness mirrors when it is seen straight on; or, for a matt one, all the light that falls on it,
// divided by pi. Each of the samples reads from a picture as coarse as the part of the sky it stands for, so that a small
// bright sun does not become a pattern of dots (Křivánek and Colbert 2008).
[numthreads(8, 8, 1)] void BlurMain(uint3 at : SV_DispatchThreadID)
{
	const float3 normal = DirectionOf(at, g_Push.Size);
	if (!g_Push.IsDiffuse && g_Push.Roughness == 0)
	{
		g_Out[at] = g_Cube.SampleLevel(g_Smooth, normal, log2(float(g_Push.SourceSize) / g_Push.Size));
		return;
	}
	float3 right, up;
	MakeBasis(normal, right, up);
	const uint count = g_Push.IsDiffuse ? 512 : 256;
	const float alpha = Square(g_Push.Roughness);
	const float texel = 4 * Pi / (6.0 * g_Push.SourceSize * g_Push.SourceSize);
	float3 sum = 0;
	float weights = 0;
	for (uint i = 0; i < count; i++)
	{
		const float2 chance = SpreadPoint(i, count);
		float3 toward;
		float density, weight;
		if (g_Push.IsDiffuse)
		{
			const float sine = sqrt(chance.y), angle = 2 * Pi * chance.x;
			toward = float3(cos(angle) * sine, sin(angle) * sine, sqrt(1 - chance.y));
			density = toward.z / Pi;
			weight = 1;
		}
		else
		{
			const float3 between = SampleGgx(chance, alpha);
			toward = reflect(float3(0, 0, -1), between);
			density = DistributeGgx(between.z, alpha) / 4;
			weight = toward.z;
		}
		if (toward.z <= 0)
			continue;
		const float mip = 0.5 * log2(1 / (count * density * texel)) + 1;
		const float3 direction = right * toward.x + up * toward.y + normal * toward.z;
		sum += g_Cube.SampleLevel(g_Smooth, direction, max(mip, 0)).rgb * weight;
		weights += weight;
	}
	g_Out[at] = float4(min(sum / max(weights, 1e-5), 60000), 1);
}

// For each angle (to the right) and roughness (down): the part of the light that is reflected is Specular * x + y.
[numthreads(8, 8, 1)] void TableMain(uint3 at : SV_DispatchThreadID)
{
	const float nDotV = (at.x + 0.5) / g_Push.Size;
	const float alpha = Square((at.y + 0.5) / g_Push.Size);
	const float3 toEye = float3(sqrt(1 - nDotV * nDotV), 0, nDotV);
	float2 sum = 0;
	const uint count = 1024;
	for (uint i = 0; i < count; i++)
	{
		const float3 between = SampleGgx(SpreadPoint(i, count), max(alpha, 1e-3));
		const float3 toward = reflect(-toEye, between);
		if (toward.z <= 0)
			continue;
		const float vDotH = saturate(dot(toEye, between));
		const float light = VisibilityGgx(toward.z, nDotV, alpha) * 4 * toward.z * vDotH / max(between.z, 1e-5);
		const float edge = pow(1 - vDotH, 5);
		sum += float2(1 - edge, edge) * light;
	}
	g_TableOut[at.xy] = sum / count;
}
