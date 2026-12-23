#pragma once
// Light that falls on a surface: suns and lamps with their shadows, and what comes from the sky.
#include "Scene.hlsli"

// The numbers go on where Scene.hlsli ends: NVRHI wants none twice in a pipeline, whatever the space.
StructuredBuffer<LightData> g_Lights : register(t3, space2); // First the suns.
StructuredBuffer<ClusterRange> g_Clusters : register(t4, space2);
StructuredBuffer<uint> g_ClusterLights : register(t5, space2);
StructuredBuffer<ShadowView> g_ShadowViews : register(t6, space2); // First the cascades of the sun.
Texture2DArray<float> g_SunShadows : register(t7, space2);
Texture2DArray<float> g_LampShadows : register(t8, space2);
Texture2D<float> g_Occlusion : register(t9, space2);
TextureCube<float4> g_SkyReflection : register(t10, space2);
TextureCube<float4> g_SkyDiffuse : register(t11, space2);
Texture2D<float2> g_ReflectionTable : register(t12, space2);
StructuredBuffer<ExposureState> g_Exposure : register(t13, space2);
TextureCube<float4> g_SkyPicture : register(t14, space2);
Texture3D<float4> g_AirLight : register(t15, space2); // What the haze before the camera adds,
Texture3D<float4> g_AirLeft : register(t16, space2);  // and how much comes through it.
SamplerComparisonState g_ShadowSampler : register(s18, space2);
SamplerState g_Smooth : register(s19, space2);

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

// 32 points spread evenly over a disk.
static const float2 DiskPoints[32] = {
	{0.12500, 0.00000}, {-0.15965, 0.14625}, {0.02444, -0.27844}, {0.20122, 0.26246},
	{-0.36927, -0.06532}, {0.34980, -0.22252}, {-0.11700, 0.43524}, {-0.22314, -0.42963},
	{0.48412, 0.17680}, {-0.50364, 0.20790}, {0.24279, -0.51882}, {0.17941, 0.57200},
	{-0.54076, -0.31338}, {0.63437, -0.13946}, {-0.38715, 0.55068}, {-0.08944, -0.69020},
	{0.54907, 0.46276}, {-0.73888, 0.03055}, {0.53896, -0.53633}, {-0.03606, 0.77979},
	{-0.51282, -0.61453}, {0.81236, 0.10930}, {-0.68831, 0.47891}, {0.18809, -0.83606},
	{0.43503, 0.75919}, {-0.85045, -0.27132}, {0.82610, -0.38168}, {-0.35789, 0.85516},
	{-0.31941, -0.88803}, {0.84991, 0.44669}, {-0.94403, 0.24884}, {0.53660, -0.83453}};

// How much of the light arrives, 0 to 1: the average of a disk around the place, whose radius is in texture coordinates.
float SampleShadow(Texture2DArray<float> map, float3 at, uint slice, float radius)
{
	float sum = 0;
	[unroll] for (uint i = 0; i < 32; i++)
		sum += map.SampleCmpLevelZero(g_ShadowSampler, float3(at.xy + DiskPoints[i] * radius, slice), at.z);
	return sum / 32;
}

// Which part of a surface is lit is only known as exactly as a texel is large. So the place that is asked about is moved off
// the surface by as much, the more the flatter the light falls.
float3 LiftOffSurface(float3 position, float3 normal, float3 towardLight, float texel, float radiusInTexels)
{
	const float cosine = saturate(dot(normal, towardLight));
	const float sine = sqrt(saturate(1 - cosine * cosine));
	return position + (normal * sine * (radiusInTexels + 1) + towardLight * 1.5) * texel;
}

float RadiusInTexels(float softness, float texel)
{
	return clamp(softness / texel, 1.5, 8.0); // More would show the single points.
}

float SunShadow(LightData light, float3 position, float3 normal, float depth)
{
	const float3 toward = -light.Direction;
	float shadow = 1;
	float weight = 1; // What is left for the next cascade.
	for (uint cascade = 0; cascade < CascadeCount && weight > 0; cascade++)
	{
		const ShadowView view = g_ShadowViews[cascade];
		const float radius = RadiusInTexels(light.ShadowSoftness, view.TexelSize);
		const float3 lifted = LiftOffSurface(position, normal, toward, view.TexelSize, radius);
		const float3 at = mul(view.ShadowFromWorld, float4(lifted, 1)).xyz;
		const float3 fromMiddle = abs(at - 0.5) * 2 + float3(radius.xx * 2 * g_Frame.SunShadowTexel, 0);
		const float edge = max(max(fromMiddle.x, fromMiddle.y), fromMiddle.z);
		if (edge >= 1)
			continue;
		// Near its edge a cascade fades into the next one, so that no line is seen where they meet.
		const float part = cascade + 1 == CascadeCount ? 1.0 : saturate((1 - edge) * 10);
		shadow -= weight * part * (1 - SampleShadow(g_SunShadows, at, cascade, radius * g_Frame.SunShadowTexel));
		weight *= 1 - part;
	}
	const float fade = saturate((depth / g_Frame.ShadowDistance - 0.9) * 10);
	return lerp(shadow, 1, fade);
}

float LampShadow(LightData light, float3 position, float3 normal, float3 toward, float distance)
{
	uint slice = light.FirstShadow;
	float along = distance;
	if (light.Kind == LightIsPoint) // The side of a cube: +X, -X, +Y, -Y, +Z, -Z.
	{
		const float3 from = -toward * distance, size = abs(from);
		const uint axis = size.x >= size.y && size.x >= size.z ? 0 : size.y >= size.z ? 1 : 2;
		slice += axis * 2 + (from[axis] < 0 ? 1 : 0);
		along = size[axis];
	}
	const ShadowView view = g_ShadowViews[slice];
	const float texel = view.TexelSize * along;
	const float radius = RadiusInTexels(light.ShadowSoftness, texel);
	const float4 at = mul(view.ShadowFromWorld, float4(LiftOffSurface(position, normal, toward, texel, radius), 1));
	if (at.w <= 0)
		return 1;
	return SampleShadow(g_LampShadows, at.xyz / at.w, slice - CascadeCount, radius * g_Frame.LampShadowTexel);
}

struct Reflection // What does not depend on the light.
{
	float3 Diffuse;
	float3 Specular; // Seen straight on.
	float Alpha;
	float3 ToEye;
	float NDotV;
	float3 Regained; // Light that bounces between microfacets more than once is lost without this (Kulla and Conty).
	float2 Table;
};

Reflection GetReflection(Surface surface, float3 toEye)
{
	Reflection reflection;
	reflection.Diffuse = surface.Color * (1 - surface.Metalness);
	reflection.Specular = lerp(0.04, surface.Color, surface.Metalness);
	reflection.Alpha = surface.Roughness * surface.Roughness;
	reflection.ToEye = toEye;
	reflection.NDotV = clamp(dot(surface.Normal, toEye), 1e-4, 1.0);
	reflection.Table =
		g_ReflectionTable.SampleLevel(g_Smooth, float2(reflection.NDotV, surface.Roughness), 0);
	const float all = reflection.Table.x + reflection.Table.y;
	reflection.Regained = 1 + reflection.Specular * (1 / max(all, 0.01) - 1);
	return reflection;
}

float3 Reflect(Surface surface, Reflection reflection, float3 toward)
{
	const float nDotL = saturate(dot(surface.Normal, toward));
	if (nDotL <= 0)
		return 0;
	const float3 between = normalize(toward + reflection.ToEye);
	const float nDotH = saturate(dot(surface.Normal, between));
	const float vDotH = saturate(dot(reflection.ToEye, between));
	const float edge = pow(1 - vDotH, 5);
	const float3 fresnel = reflection.Specular + (saturate(50 * reflection.Specular.g) - reflection.Specular) * edge;
	const float3 specular = fresnel * reflection.Regained * DistributeGgx(nDotH, reflection.Alpha) *
							VisibilityGgx(nDotL, reflection.NDotV, reflection.Alpha);
	return (reflection.Diffuse * (1 - fresnel) / Pi + specular) * nDotL;
}

float3 LightFrom(LightData light, Surface surface, Reflection reflection, float3 position)
{
	const float3 between = light.Position - position;
	const float squared = max(dot(between, between), 1e-4);
	const float distance = sqrt(squared);
	const float3 toward = between / distance;
	const float end = saturate(1 - Square(squared * light.InverseRangeSquared));
	float strength = end / squared;
	if (light.Kind == LightIsSpot)
		strength *= Square(saturate(dot(-toward, light.Direction) * light.ConeScale + light.ConeOffset));
	if (strength <= 0 || dot(surface.Normal, toward) <= 0)
		return 0;
	if (light.FirstShadow >= 0)
		strength *= LampShadow(light, position, surface.FlatNormal, toward, distance);
	return light.Color * strength * Reflect(surface, reflection, toward);
}

float3 TurnToSky(float3 direction)
{
	return float3(dot(g_Frame.SkyTurnX, direction), direction.y, dot(g_Frame.SkyTurnZ, direction));
}

// Shade in a corner is not black: what falls in there bounces, and takes on the colour (Jimenez et al. 2016).
float3 BounceOcclusion(float visible, float3 color)
{
	const float3 a = 2.0404 * color - 0.3324, b = -4.7951 * color + 0.6417, c = 2.7552 * color + 0.6903;
	return max(visible, ((visible * a + b) * visible + c) * visible);
}

float3 LightFromSky(Surface surface, Reflection reflection, float screenOcclusion)
{
	const float visible = min(surface.Occlusion, screenOcclusion);
	const float3 irradiance = g_SkyDiffuse.SampleLevel(g_Smooth, TurnToSky(surface.Normal), 0).rgb;
	const float3 mirrored = reflect(-reflection.ToEye, surface.Normal);
	const float3 reflected =
		g_SkyReflection.SampleLevel(g_Smooth, TurnToSky(mirrored), surface.Roughness * g_Frame.SkyLastMip).rgb;

	// Fdez-Aguera 2019: what is reflected once, and what is after more bounces between the microfacets.
	const float3 once = reflection.Specular * reflection.Table.x + reflection.Table.y;
	const float lost = 1 - (reflection.Table.x + reflection.Table.y);
	const float3 average = reflection.Specular + (1 - reflection.Specular) / 21;
	const float3 more = once * average / (1 - average * lost) * lost;
	const float3 diffuse = reflection.Diffuse * (1 - once - more) + more;

	// Reflections are hidden where the corner is, the more so the smoother the surface (Lagarde and de Rousiers 2014).
	const float hidden = saturate(pow(reflection.NDotV + visible, exp2(-16 * reflection.Alpha - 1)) - 1 + visible);
	const float horizon = Square(saturate(1 + 1.3 * dot(mirrored, surface.FlatNormal)));
	return (diffuse * irradiance * BounceOcclusion(visible, surface.Color) + once * reflected * hidden * horizon) *
		   g_Frame.SkyLight;
}

// A surface as it is seen through the air before it. Both kinds of light are multiplied with the exposure already.
float3 SeeThroughAir(float3 light, float3 position, float2 pixel, float exposure)
{
	if (g_Frame.AirPerMetre <= 0)
		return light;
	const float distance = g_Frame.IsOrthographic ? dot(position - g_Frame.CameraPosition, g_Frame.CameraForward)
												  : length(position - g_Frame.CameraPosition);
	// Slices lie farther and farther apart, and each has what there is up to its end.
	const float slice = sqrt(max(distance, 0) * g_Frame.AirPerMetre) * AirVolumeSize;
	const float3 at = float3(pixel * g_Frame.PixelSize, (slice - 0.5) / AirVolumeSize);
	float3 left = g_AirLeft.SampleLevel(g_Smooth, at, 0).rgb;
	float3 added = g_AirLight.SampleLevel(g_Smooth, at, 0).rgb;
	if (slice < 1) // Before the end of the first: as much of it as fog gives on that way.
	{
		const float3 all = left;
		left = pow(all, slice * slice);
		added *= (1 - left) / max(1 - all, 1e-6);
	}
	return light * left + added * g_Frame.SkyLight * exposure;
}

// Everything that comes from the surface to the eye.
float3 Shade(Surface surface, float3 position, float2 pixel, float screenOcclusion)
{
	const float depth = dot(position - g_Frame.CameraPosition, g_Frame.CameraForward);
	const float3 toEye =
		g_Frame.IsOrthographic ? -g_Frame.CameraForward : normalize(g_Frame.CameraPosition - position);
	const Reflection reflection = GetReflection(surface, toEye);
	float3 light = surface.Emission + LightFromSky(surface, reflection, screenOcclusion);

	for (uint i = 0; i < g_Frame.SunCount; i++)
	{
		const LightData sun = g_Lights[i];
		float3 strength = sun.Color;
		if (dot(surface.Normal, -sun.Direction) <= 0)
			continue;
		if (int(i) == g_Frame.ShadowedSun)
			strength *= SunShadow(sun, position, surface.FlatNormal, depth);
		light += strength * Reflect(surface, reflection, -sun.Direction);
	}

	const uint2 tile = min(uint2(pixel * g_Frame.PixelSize * float2(ClusterColumns, ClusterRows)),
		uint2(ClusterColumns, ClusterRows) - 1);
	const uint slice =
		clamp(log2(max(depth, 1e-4)) * g_Frame.SliceScale + g_Frame.SliceOffset, 0, ClusterSlices - 1);
	const ClusterRange range = g_Clusters[(slice * ClusterRows + tile.y) * ClusterColumns + tile.x];
	for (uint j = 0; j < range.Count; j++)
		light += LightFrom(g_Lights[g_ClusterLights[range.First + j]], surface, reflection, position);
	return light;
}
