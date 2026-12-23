#pragma once
// A picture of light: numbers without an upper limit, as cameras record a sky. Radiance files (.hdr).
#include "Engine/Core/Result.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace Engine
{

struct HdrImage // Red, green and blue, linear; the top row first.
{
	uint32_t Width = 0, Height = 0;
	std::vector<float> Pixels;

	HdrImage() = default;
	HdrImage(uint32_t width, uint32_t height)
		: Width(width),
		  Height(height),
		  Pixels(size_t(width) * height * 3)
	{
	}
	float* At(uint32_t x, uint32_t y) { return &Pixels[(size_t(y) * Width + x) * 3]; }
	const float* At(uint32_t x, uint32_t y) const { return &Pixels[(size_t(y) * Width + x) * 3]; }
};

Result<HdrImage> DecodeHdr(std::span<const std::byte> bytes);
// Without compression, for tests and tools.
std::vector<std::byte> EncodeHdr(const HdrImage& image);

} // namespace Engine
