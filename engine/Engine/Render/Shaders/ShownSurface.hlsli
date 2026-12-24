#pragma once
// The last steps to a pixel, which all surfaces share.
#include "Lighting.hlsli"

// Where the normal changes a lot from one pixel to the next, highlights would flicker: the surface counts as rougher
// there (Tokuyoshi and Kaplanyan 2019).
float RoughnessAcrossPixel(Surface surface)
{
	const float3 acrossX = ddx(surface.Normal), acrossY = ddy(surface.Normal);
	const float spread = min(0.25 * (dot(acrossX, acrossX) + dot(acrossY, acrossY)) * 2, 0.18);
	const float alpha = Square(max(surface.Roughness, 0.045));
	return sqrt(sqrt(saturate(alpha * alpha + spread)));
}

float3 MissingPattern(float2 pixel)
{
	return select((uint(pixel.x) / 8 + uint(pixel.y) / 8) % 2 == 0, float3(1, 0, 1), float3(0.02, 0, 0.02));
}

float4 ShowSurface(Surface surface, MaterialData material, float3 position, float2 pixel)
{
	const bool isTransparent = material.Flags & MaterialIsTransparent;
	const float occlusion = isTransparent ? 1.0 : 1 - g_Frame.Occlusion * (1 - g_Occlusion.Load(int3(pixel, 0)));
	const float exposure = g_Exposure[0].Used;

	float3 light;
	if (material.Flags & MaterialIsMissing)
		light = MissingPattern(pixel);
	else if (g_Frame.Show == ShowOcclusion)
		light = min(occlusion, surface.Occlusion);
	else if (g_Frame.Show == ShowNormals)
		light = surface.Normal * 0.5 + 0.5;
	else if (material.Flags & MaterialIsUnlit)
		light = surface.Color + surface.Emission;
	else
		light = Shade(surface, position, pixel, occlusion) * exposure;
	if (g_Frame.Show == 0)
		light = SeeThroughAir(light, position, pixel, exposure);
	// Whatever a scene may contain, one pixel must not spread through the whole picture as "not a number".
	light = clamp(light, 0, 60000);
	const float opacity = isTransparent ? saturate(surface.Opacity) : 1.0;
	return float4(light * opacity, opacity);
}
