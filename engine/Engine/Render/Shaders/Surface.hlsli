#pragma once
// What a surface is like at one place, whoever says so: a material's own values, or the nodes of a shader. Lighting.hlsli
// makes light of it.
struct Surface
{
	float3 Color;
	float Opacity;
	float3 Normal;
	float3 FlatNormal; // Of the triangle, without the normal map.
	float Metalness;
	float Roughness;
	float Occlusion;
	float3 Emission;
};
