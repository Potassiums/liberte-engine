// Draws only how far away things are: once for each shadow map, and once for the camera, together with the normals.
#include "Scene.hlsli"

[[vk::push_constant]] ConstantBuffer<ShadowPush> g_Push;

struct Drawn
{
	precise float4 Position : SV_Position;
	float3 Normal : NORMAL;
	float2 Uv : TEXCOORD0;
	float Opacity : OPACITY;
	nointerpolation uint Material : MATERIAL;
};

float4 ShadowVertex([[vk::location(0)]] float3 position : POSITION, uint index : SV_InstanceID) : SV_Position
{
	return mul(g_Push.ClipFromWorld, float4(ToWorld(g_Instances[g_Drawn[index]], position), 1));
}

Drawn ShadowCutoutVertex(VertexInput input, uint index : SV_InstanceID)
{
	const Instance instance = g_Instances[g_Drawn[index]];
	Drawn output;
	output.Position = mul(g_Push.ClipFromWorld, float4(ToWorld(instance, input.Position), 1));
	output.Normal = 0;
	output.Uv = PlaceUv(g_Materials[instance.Material], input.Uv);
	output.Opacity = input.Color.a * g_Materials[instance.Material].Color.a;
	output.Material = instance.Material;
	return output;
}

void ShadowCutoutPixel(Drawn input)
{
	CutOut(g_Materials[input.Material], input.Uv, input.Opacity);
}

Drawn PrepassVertex(VertexInput input, uint index : SV_InstanceID)
{
	const Instance instance = g_Instances[g_Drawn[index]];
	Drawn output;
	output.Position = mul(g_Frame.ClipFromWorld, float4(ToWorld(instance, input.Position), 1));
	output.Normal = TurnNormalToWorld(instance, input.Normal.xyz);
	output.Uv = PlaceUv(g_Materials[instance.Material], input.Uv);
	output.Opacity = input.Color.a * g_Materials[instance.Material].Color.a * TintOf(instance).a;
	output.Material = instance.Material;
	return output;
}

float2 PrepassPixel(Drawn input, bool isFront : SV_IsFrontFace) : SV_Target
{
	const float3 normal = normalize(input.Normal);
	return PackNormal(isFront ? normal : -normal);
}

float2 PrepassCutoutPixel(Drawn input, bool isFront : SV_IsFrontFace) : SV_Target
{
	CutOut(g_Materials[input.Material], input.Uv, input.Opacity);
	return PrepassPixel(input, isFront);
}
