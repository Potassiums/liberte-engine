#include "Editor/Window/Start/Lettering.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <vector>

// The part of Dear ImGui that reads fonts. The library keeps its own copy to itself.
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4505) // Functions that nobody calls.
#else
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include <imstb_truetype.h>

namespace Engine::Editor::Ui
{

namespace
{

// The next letter of a text, which is moved on past it. What is no UTF-8 is a letter that no font has.
int TakeLetter(std::string_view& text)
{
	const auto first = static_cast<unsigned char>(text.front());
	const size_t length = first < 0x80 ? 1 : first < 0xE0 ? 2 : first < 0xF0 ? 3 : 4;
	int letter = length == 1 ? first : first & (0x7F >> length);
	for (size_t i = 1; i < std::min(length, text.size()); i++)
		letter = letter << 6 | (static_cast<unsigned char>(text[i]) & 0x3F);
	text.remove_prefix(std::min(length, text.size()));
	return letter;
}

} // namespace

struct Lettering::Font
{
	stbtt_fontinfo Info{};
	float Ascent = 0, Descent = 0; // Of a font that is one pixel large.

	// Calls draw(glyph, x) for each letter, and returns where the next one would begin.
	template <class Draw>
	float Each(std::string_view text, const Look& look, const Draw& draw) const
	{
		const float scale = stbtt_ScaleForMappingEmToPixels(&Info, look.Size);
		const auto advanceOf = [&](int glyph)
		{
			int advance = 0, side = 0;
			stbtt_GetGlyphHMetrics(&Info, glyph, &advance, &side);
			return float(advance) * scale;
		};
		float widest = 0;
		for (int figure = '0'; look.HasEqualFigures && figure <= '9'; figure++)
			widest = std::max(widest, advanceOf(stbtt_FindGlyphIndex(&Info, figure)));

		float x = 0;
		int last = 0;
		while (!text.empty())
		{
			const int letter = TakeLetter(text);
			const int glyph = stbtt_FindGlyphIndex(&Info, letter);
			const bool isFigure = look.HasEqualFigures && letter >= '0' && letter <= '9';
			if (last && !isFigure)
				x += float(stbtt_GetGlyphKernAdvance(&Info, last, glyph)) * scale;
			const float advance = advanceOf(glyph);
			draw(glyph, isFigure ? x + (widest - advance) / 2 : x);
			x += isFigure ? widest : advance;
			last = isFigure ? 0 : glyph;
		}
		return x;
	}
};

Lettering::Lettering(std::span<const unsigned char> font)
	: m_Font(std::make_unique<Font>())
{
	[[maybe_unused]] const int isRead = stbtt_InitFont(&m_Font->Info, font.data(), 0);
	assert(isRead); // They are the program's own.
	int ascent = 0, descent = 0, gap = 0;
	stbtt_GetFontVMetrics(&m_Font->Info, &ascent, &descent, &gap);
	const float scale = stbtt_ScaleForMappingEmToPixels(&m_Font->Info, 1);
	m_Font->Ascent = float(ascent) * scale;
	m_Font->Descent = float(-descent) * scale;
}

Lettering::~Lettering() = default;

float Lettering::WidthOf(std::string_view text, const Look& look) const
{
	return m_Font->Each(text, look, [](int, float) {});
}

float Lettering::BaseOf(float top, float height, const Look& look) const
{
	return top + (height - (m_Font->Ascent + m_Font->Descent) * look.Size) / 2 + m_Font->Ascent * look.Size;
}

void Lettering::Write(Image& into, vec2 at, std::string_view text, const Look& look) const
{
	const float scale = stbtt_ScaleForMappingEmToPixels(&m_Font->Info, look.Size), base = std::round(at.y);
	std::vector<unsigned char> letter;
	m_Font->Each(text, look,
		[&](int glyph, float offset)
		{
			const float x = at.x + offset, whole = std::floor(x);
			int left = 0, top = 0, right = 0, bottom = 0;
			stbtt_GetGlyphBitmapBoxSubpixel(
				&m_Font->Info, glyph, scale, scale, x - whole, 0, &left, &top, &right, &bottom);
			const int width = right - left, height = bottom - top;
			if (width <= 0 || height <= 0) // A gap.
				return;
			letter.assign(size_t(width) * size_t(height), 0);
			stbtt_MakeGlyphBitmapSubpixel(
				&m_Font->Info, letter.data(), width, height, width, scale, scale, x - whole, 0, glyph);
			for (int row = 0; row < height; row++)
				for (int column = 0; column < width; column++)
				{
					const int toX = int(whole) + left + column, toY = int(base) + top + row;
					const int share = letter[size_t(row) * size_t(width) + size_t(column)];
					if (share == 0 || toX < 0 || toY < 0 || toX >= int(into.Width) || toY >= int(into.Height))
						continue;
					uint8_t* pixel = into.At(uint32_t(toX), uint32_t(toY));
					for (int c = 0; c < 3; c++)
						pixel[c] = uint8_t((pixel[c] * (255 - share) + look.Color[c] * share + 127) / 255);
				}
		});
}

} // namespace Engine::Editor::Ui

#ifdef _MSC_VER
#pragma warning(pop)
#else
#pragma GCC diagnostic pop
#endif
