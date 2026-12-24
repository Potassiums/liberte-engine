#pragma once
// Writes into a picture in memory, for what has to be seen before there is a graphics card and an interface.
#include "Engine/Core/Image.h"
#include "Engine/Math/Math.h"

#include <memory>
#include <span>
#include <string_view>

namespace Engine::Editor::Ui
{

class Lettering
{
public:
	// The bytes of a TrueType font, which have to outlive it.
	explicit Lettering(std::span<const unsigned char> font);
	~Lettering();
	Lettering(const Lettering&) = delete;
	Lettering& operator=(const Lettering&) = delete;

	struct Look
	{
		float Size = 16; // Pixels, as designers count them: of the square a letter is drawn in.
		glm::u8vec3 Color{0};
		bool HasEqualFigures = false; // So that a number that counts up does not tremble.
	};
	float WidthOf(std::string_view text, const Look& look) const;
	// `at`: the left end of the line the letters stand on.
	void Write(Image& into, vec2 at, std::string_view text, const Look& look) const;
	// Where that line is in a row of text that begins at `top` and is so high.
	float BaseOf(float top, float height, const Look& look) const;

private:
	struct Font;
	std::unique_ptr<Font> m_Font;
};

} // namespace Engine::Editor::Ui
