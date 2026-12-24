#pragma once
#include "Engine/Assets/Asset.h"
#include "Engine/Assets/SpriteSheet.h"
#include "Engine/Core/HdrImage.h"
#include "Engine/Core/Image.h"
#include "Engine/Reflect/Type.h"

namespace Engine
{

enum class TextureFilter : uint8_t
{
	Smooth,
	Pixelated, // Seen from close by, each pixel is a square.
};
void Describe(EnumBuilder<TextureFilter>& type);

enum class TextureWrap : uint8_t
{
	Repeat,
	Mirror,
	Clamp, // The outermost pixels go on and on.
};
void Describe(EnumBuilder<TextureWrap>& type);

struct TextureSettings
{
	TextureFilter Filter = TextureFilter::Smooth;
	TextureWrap WrapU = TextureWrap::Repeat;
	TextureWrap WrapV = TextureWrap::Repeat;
	SpriteSheet Sheet;
};
void Describe(StructBuilder<TextureSettings>& type);

struct Texture
{
	static constexpr const char* s_AssetKind = "Texture";
	// One of the two is empty. Whether the first one's numbers are colours or something else depends on what a material
	// uses it for.
	Image Picture;
	HdrImage Light;
	TextureSettings Settings;

	bool IsHdr() const { return Light.Width > 0; }
	uvec2 Size() const { return IsHdr() ? uvec2(Light.Width, Light.Height) : uvec2(Picture.Width, Picture.Height); }
};

AssetImporter MakePictureImporter(); // PNG, JPEG and Radiance.

} // namespace Engine
