#pragma once
// What every pass needs that draws the things in a scene.
#include "Common.hlsli"

ConstantBuffer<FrameConstants> g_Frame : register(b0, space0);
StructuredBuffer<Instance> g_Instances : register(t0, space0);
StructuredBuffer<uint> g_Drawn : register(t1, space0); // Which instances a draw call is for.
StructuredBuffer<MaterialData> g_Materials : register(t2, space0);
SamplerState g_Samplers[SamplerCount] : register(s0, space0);
[[vk::binding(0, 1)]] Texture2D g_Textures[] : register(t0, space1);

struct VertexInput
{
	[[vk::location(0)]] float3 Position : POSITION;
	[[vk::location(1)]] float2 Uv : TEXCOORD0;
	[[vk::location(2)]] float4 Color : COLOR;
	[[vk::location(3)]] float4 Normal : NORMAL;
	[[vk::location(4)]] float4 Tangent : TANGENT;
	[[vk::location(5)]] float2 SecondUv : TEXCOORD1;
};

float3 ToWorld(Instance instance, float3 position)
{
	const float4 at = float4(position, 1);
	return float3(dot(instance.WorldRow0, at), dot(instance.WorldRow1, at), dot(instance.WorldRow2, at));
}

float3 TurnToWorld(Instance instance, float3 direction)
{
	return float3(dot(instance.WorldRow0.xyz, direction), dot(instance.WorldRow1.xyz, direction),
		dot(instance.WorldRow2.xyz, direction));
}

// A normal keeps standing upright on its surface when the thing is stretched: it takes the cofactors, not the matrix.
float3 TurnNormalToWorld(Instance instance, float3 normal)
{
	const float3 x = instance.WorldRow0.xyz, y = instance.WorldRow1.xyz, z = instance.WorldRow2.xyz;
	const float3 turned = float3(dot(cross(y, z), normal), dot(cross(z, x), normal), dot(cross(x, y), normal));
	return dot(x, cross(y, z)) < 0 ? -turned : turned; // Mirrored.
}

// Of particles: seven bits for each colour, three for how often they are doubled, and eight for the opacity.
float4 TintOf(Instance instance)
{
	if (instance.Tint == 0)
		return 1;
	const uint3 parts = uint3(instance.Tint, instance.Tint >> 7, instance.Tint >> 14) & 127;
	return float4(parts / 127.0 * (1u << (instance.Tint >> 21 & 7)), (instance.Tint >> 24) / 255.0);
}

float2 PlaceUv(MaterialData material, float2 uv)
{
	return float2(dot(material.UvTurn.xy, uv), dot(material.UvTurn.zw, uv)) + material.UvOffset;
}

float4 SampleTexture(uint texture, float2 uv)
{
	const uint place = NonUniformResourceIndex(texture & 0xffffff), sampler = NonUniformResourceIndex(texture >> 24);
	return g_Textures[place].Sample(g_Samplers[sampler], uv);
}

// Leaves would get thinner with distance, since the smaller pictures of a texture are averages: the edge is moved to make up
// for it.
void CutOut(MaterialData material, float2 uv, float opacity)
{
	if (!(material.Flags & MaterialIsCutout))
		return;
	if (material.ColorTexture != NoTexture)
	{
		const uint place = NonUniformResourceIndex(material.ColorTexture & 0xffffff);
		const uint sampler = NonUniformResourceIndex(material.ColorTexture >> 24);
		const float mip = g_Textures[place].CalculateLevelOfDetail(g_Samplers[sampler], uv);
		opacity *= g_Textures[place].Sample(g_Samplers[sampler], uv).a * (1 + max(mip, 0) * 0.25);
	}
	if (opacity < material.CutoutLevel)
		discard;
}
