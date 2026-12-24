#pragma once
// A picture in memory, and PNG and JPEG files.
#include "Engine/Core/Result.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

namespace Engine
{

struct Image // Eight bits each of red, green, blue and alpha; the top row first.
{
	uint32_t Width = 0, Height = 0;
	std::vector<uint8_t> Pixels;

	Image() = default;
	Image(uint32_t width, uint32_t height)
		: Width(width),
		  Height(height),
		  Pixels(size_t(width) * height * 4)
	{
	}
	uint8_t* At(uint32_t x, uint32_t y) { return &Pixels[(size_t(y) * Width + x) * 4]; }
	const uint8_t* At(uint32_t x, uint32_t y) const { return &Pixels[(size_t(y) * Width + x) * 4]; }
};

std::vector<std::byte> EncodePng(const Image& image);
// Any PNG but interlaced ones. Sixteen bits become eight.
Result<Image> DecodePng(std::span<const std::byte> bytes);

bool IsJpeg(std::span<const std::byte> bytes); // By how it begins.
// Of one that was cut short, the missing part may come out grey instead of as an error.
Result<Image> DecodeJpeg(std::span<const std::byte> bytes);
// Whichever of the two it is, whatever the file is called.
Result<Image> DecodeImage(std::span<const std::byte> bytes);

Result<void> SavePng(const std::filesystem::path& path, const Image& image);
Result<Image> LoadPng(const std::filesystem::path& path);
Result<Image> LoadPicture(const std::filesystem::path& path); // Not LoadImage: windows.h has a macro of that name.

// In another size. It fills all of it and keeps its shape: what is too much of it is cut off, at the left and at the
// top by these shares of that.
Image Scaled(const Image& image, uint32_t width, uint32_t height, float left = 0.5f, float top = 0.5f);

// How far two pictures are apart. Pictures of different size have nothing in common: Share is 1.
struct ImageDifference
{
	double Share = 0;   // Of the pixels, those with a channel that is off by more than the tolerance.
	int Greatest = 0;   // The largest distance of any channel, 0 to 255.
	double Average = 0; // Of all channels.
};
ImageDifference Compare(const Image& a, const Image& b, int tolerance);

} // namespace Engine
