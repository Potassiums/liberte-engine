#pragma once
// Where the letters of a text go: in lines, one after the other, with those that belong closer together closer
// together. Everything is in the units the text's size is given in, so its lines break at the same words however large
// it is shown.
#include "Engine/Interface/Font.h"
#include "Engine/Interface/InterfaceComponents.h"

#include <limits>
#include <memory>
#include <span>
#include <unordered_map>
#include <unordered_set>

namespace Engine
{

struct TextGlyph
{
	uint32_t Glyph = 0;
	uint32_t Font = 0; // In TextLines.Fonts.
	float X = 0;       // Where it begins, from the beginning of its line.
	uint32_t Byte = 0; // Which character of the text it is, by its first byte.
};

struct TextLine
{
	uint32_t First = 0; // Of the glyphs.
	uint32_t Count = 0;
	float Width = 0;
	float Baseline = 0; // On which its letters stand, from the top of the text.
};

struct TextLines
{
	std::vector<std::shared_ptr<const Font>> Fonts;
	std::vector<TextGlyph> Glyphs;
	std::vector<TextLine> Lines;
	vec2 Size{0.0f};
};

struct TextLook // What of a Label decides where its letters go.
{
	float Size = 32;
	float LineHeight = 1.2f;
	float Spacing = 0;
	bool HasEvenDigits = false;
};

inline constexpr size_t s_LongestText = 20000; // Bytes. What is longer ends there.

// The first font that has a character is taken for it; if none has it, the first one's sign for that. There has to be
// one. Lines are no longer than `width` if there is a place in them where they can be broken.
TextLines SetText(std::string_view text, const TextLook& look, std::vector<std::shared_ptr<const Font>> fonts,
	float width = std::numeric_limits<float>::infinity());

// Remembers fonts and texts from one picture to the next. Assets keep one: assets.Kept<TextBook>().
class TextBook
{
public:
	static constexpr const char* s_KeptName = "TextBook";

	explicit TextBook(AssetView& assets)
		: m_Assets(assets)
	{
	}
	// `width`: what its Box has, for one that Wraps. Endless: as long as its lines are.
	std::shared_ptr<const TextLines> Get(const Label& label, float width);
	// Inter if it has none, or one that cannot be read, which is said once in the log.
	std::shared_ptr<const Font> FontOf(AssetId id);

private:
	struct Entry
	{
		std::shared_ptr<const TextLines> Lines;
		uint64_t LastUse = 0;
	};
	void Refresh();

	AssetView& m_Assets;
	uint64_t m_Revision = 0;
	uint64_t m_Uses = 0;
	uint64_t m_LastCleaned = 0;
	std::unordered_map<AssetId, std::shared_ptr<const Font>> m_Fonts;
	std::unordered_map<uint64_t, Entry> m_Texts;
	std::unordered_set<AssetId> m_Complained;
};

} // namespace Engine
