#pragma once
// Colours in the engine are amounts of light: twice the number is twice the light. Those of pictures and screens are
// not, but follow the eye (sRGB).
#include "Engine/Math/Math.h"

#include <algorithm>
#include <bit>
#include <cstdint>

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

// Four numbers of sixteen bits, as shaders take them apart with f16tof32. Nothing below zero.
inline uvec2 PackHalves(const vec4& color)
{
	const auto half = [](float value)
	{
		const float scaled =
			std::min(std::max(0.0f, value), 65504.0f) * 0x1p-112f; // So the exponent begins at the same one.
		return (std::bit_cast<uint32_t>(scaled) + 0x1000) >> 13;
	};
	return {half(color.r) | half(color.g) << 16, half(color.b) | half(color.a) << 16};
}

} // namespace Engine
