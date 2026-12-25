// Draws things with their materials and all light.
#include "ShownSurface.hlsli"

struct Drawn
{
	precise float4 Position : SV_Position;
	float3 World : WORLD;
	float3 Normal : NORMAL;
	float4 Tangent : TANGENT;
	float2 Uv : TEXCOORD0;
	float2 SecondUv : TEXCOORD1;
	float4 Color : COLOR;
	nointerpolation uint Material : MATERIAL;
};

Drawn SurfaceVertex(VertexInput input, uint index : SV_InstanceID)
{
	const Instance instance = g_Instances[g_Drawn[index]];
	const MaterialData material = g_Materials[instance.Material];
	Drawn output;
	output.World = ToWorld(instance, input.Position);
	output.Position = mul(g_Frame.ClipFromWorld, float4(ToWorld(instance, input.Position), 1));
	output.Normal = normalize(TurnNormalToWorld(instance, input.Normal.xyz));
	output.Tangent.xyz = normalize(TurnToWorld(instance, input.Tangent.xyz));
	const bool isMirrored =
		dot(instance.WorldRow0.xyz, cross(instance.WorldRow1.xyz, instance.WorldRow2.xyz)) < 0;
	output.Tangent.w = (input.Tangent.w < 0) != isMirrored ? -1 : 1;
	output.Uv = PlaceUv(material, input.Uv);
	output.SecondUv = PlaceUv(material, input.SecondUv);
	output.Color = input.Color * material.Color * TintOf(instance);
	output.Material = instance.Material;
	return output;
}

Surface GetSurface(MaterialData material, Drawn input, bool isFront)
{
	Surface surface;
	float4 color = input.Color;
	if (material.ColorTexture != NoTexture)
		color *= SampleTexture(material.ColorTexture, input.Uv);
	surface.Color = color.rgb;
	surface.Opacity = color.a;

	surface.FlatNormal = normalize(isFront ? input.Normal : -input.Normal);
	surface.Normal = surface.FlatNormal;
	if (material.NormalTexture != NoTexture)
	{
		float3 bent;
		bent.xy = (SampleTexture(material.NormalTexture, input.Uv).xy * 2 - 1) * material.NormalStrength;
		bent.z = sqrt(saturate(1 - dot(bent.xy, bent.xy)));
		const float side = isFront ? 1 : -1;
		const float3 tangent = input.Tangent.xyz * side, normal = surface.FlatNormal;
		const float3 bitangent = cross(input.Normal, input.Tangent.xyz) * input.Tangent.w * side;
		surface.Normal = normalize(tangent * bent.x + bitangent * bent.y + normal * max(bent.z, 0.05));
	}

	surface.Metalness = material.Metalness;
	surface.Roughness = material.Roughness;
	if (material.MetalRoughTexture != NoTexture)
	{
		const float2 values = SampleTexture(material.MetalRoughTexture, input.Uv).bg;
		surface.Metalness *= values.x;
		surface.Roughness *= values.y;
	}
	surface.Roughness = RoughnessAcrossPixel(surface);

	surface.Occlusion = 1;
	if (material.OcclusionTexture != NoTexture)
	{
		const float2 uv = material.Flags & MaterialUsesSecondUv ? input.SecondUv : input.Uv;
		surface.Occlusion = 1 + material.OcclusionStrength * (SampleTexture(material.OcclusionTexture, uv).r - 1);
	}
	surface.Emission = material.Emission;
	if (material.EmissionTexture != NoTexture)
		surface.Emission *= SampleTexture(material.EmissionTexture, input.Uv).rgb;
	return surface;
}

float4 SurfacePixel(Drawn input, bool isFront : SV_IsFrontFace) : SV_Target
{
	const MaterialData material = g_Materials[input.Material];
	return ShowSurface(GetSurface(material, input, isFront), material, input.World, input.Position.xy);
}

// --- the sky behind everything ---

ScreenVertex SkyVertex(uint index : SV_VertexID)
{
	ScreenVertex output;
	output.Uv = float2((index << 1) & 2, index & 2);
	output.Position = float4(output.Uv * float2(2, -2) + float2(-1, 1), 0, 1); // Infinitely far away.
	return output;
}

float4 SkyPixel(ScreenVertex input) : SV_Target
{
	float3 direction = g_Frame.CameraForward;
	if (!g_Frame.IsOrthographic)
	{
		const float4 at = mul(g_Frame.WorldFromClip, float4(input.Uv * float2(2, -2) + float2(-1, 1), 1, 1));
		direction = normalize(at.xyz / at.w - g_Frame.CameraPosition);
	}
	const float3 light = g_SkyPicture.SampleLevel(g_Smooth, TurnToSky(direction), 0).rgb;
	return float4(clamp(light * g_Frame.SkyLight * g_Exposure[0].Used, 0, 60000), 1);
}
