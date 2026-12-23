// stb_image is kept to this file and to JPEG: PNG has a reader of our own, and what is not compiled cannot be attacked
// by a damaged file.
#include "Engine/Core/Image.h"

#include <climits>
#include <cstring>
#include <memory>
#include <string>

#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 16384 // As for PNG.
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4505) // Functions of it that are not used here.
#else
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include <stb_image.h>
#ifdef _MSC_VER
#pragma warning(pop)
#else
#pragma GCC diagnostic pop
#endif

namespace Engine
{

bool IsJpeg(std::span<const std::byte> bytes)
{
	return bytes.size() >= 3 && bytes[0] == std::byte{0xff} && bytes[1] == std::byte{0xd8} &&
		   bytes[2] == std::byte{0xff};
}

Result<Image> DecodeJpeg(std::span<const std::byte> bytes)
{
	if (!IsJpeg(bytes))
		return Error{"this is not a JPEG picture"};
	if (bytes.size() > size_t(INT_MAX))
		return Error{"the picture is too large: at most 2 GB"};
	int width = 0, height = 0, channels = 0;
	const std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
		stbi_load_from_memory(
			reinterpret_cast<const stbi_uc*>(bytes.data()), int(bytes.size()), &width, &height, &channels, 4),
		stbi_image_free);
	if (!pixels)
		return Error{std::string("the JPEG picture cannot be read: ") + stbi_failure_reason()};
	Image image{uint32_t(width), uint32_t(height)};
	std::memcpy(image.Pixels.data(), pixels.get(), image.Pixels.size());
	return image;
}

} // namespace Engine
