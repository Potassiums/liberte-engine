#pragma once
// Colours in the engine are amounts of light: twice the number is twice the light. Those of pictures and screens are
// not, but follow the eye (sRGB).
#include "Engine/Math/Math.h"

namespace Engine
{

inline vec3 ToSrgb(const vec3& light)
{
	const vec3 color = max(light, vec3(0.0f));
	return mix(color * 12.92f, 1.055f * pow(color, vec3(1 / 2.4f)) - 0.055f, greaterThan(color, vec3(0.0031308f)));
}

inline vec3 FromSrgb(const vec3& screen)
{
	const vec3 color = max(screen, vec3(0.0f));
	return mix(color / 12.92f, pow((color + 0.055f) / 1.055f, vec3(2.4f)), greaterThan(color, vec3(0.04045f)));
}

} // namespace Engine
