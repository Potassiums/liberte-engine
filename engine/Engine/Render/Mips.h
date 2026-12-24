#pragma once
// The smaller and smaller pictures of a texture, for what is far away.
#include "Engine/Core/Image.h"

#include <vector>

namespace Engine
{

enum class TextureUse : uint8_t
{
	Color,  // As a screen shows it (sRGB). It is averaged as light, and what cannot be seen does not count.
	Data,   // Numbers.
	Normal, // Directions.
	Sprite, // Color, multiplied with the opacity: what cannot be seen then leaves no fringe around a shape.
};

// Makes a picture into one for sprites. MakeMips takes it like that.
void MultiplyOpacity(Image& image);

// Each half the size of the one before, down to a single pixel; without the picture itself.
std::vector<Image> MakeMips(const Image& image, TextureUse use);

} // namespace Engine
