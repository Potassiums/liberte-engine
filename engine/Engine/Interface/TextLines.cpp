#include "Engine/Interface/TextLines.h"

#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/Log.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <format>

namespace Engine
{

namespace
{

// The next character, and on past it. What is no UTF-8 gives the sign for that.
char32_t Next(std::string_view text, size_t& at)
{
	const auto byte = [&](size_t i) { return i < text.size() ? static_cast<uint8_t>(text[i]) : uint8_t(0); };
	const uint8_t first = byte(at);
	const size_t more = first < 0x80 ? 0 : (first >> 5) == 6 ? 1 : (first >> 4) == 14 ? 2 : (first >> 3) == 30 ? 3 : 4;
	if (more == 4)
	{
		at++;
		return 0xfffd;
	}
	char32_t character = more == 0 ? first : first & (0x3f >> more);
	for (size_t i = 1; i <= more; i++)
	{
		if ((byte(at + i) >> 6) != 2)
		{
			at += i;
			return 0xfffd;
		}
		character = character << 6 | (byte(at + i) & 0x3f);
	}
	at += more + 1;
	return character;
}

bool IsSpace(char32_t character)
{
	return character == U' ' || character == U'\t' || character == 0x200b || character == 0x3000 ||
		   (character >= 0x2000 && character <= 0x200a && character != 0x2007);
}

// Signs that say something about others and are nothing themselves.
bool IsUnseen(char32_t character)
{
	return (character < 32 && character != U'\t') || (character >= 0x7f && character < 0xa0) || character == 0xad ||
		   (character >= 0x200b && character <= 0x200f) || (character >= 0x202a && character <= 0x202e) ||
		   (character >= 0xfe00 && character <= 0xfe0f) || character == 0xfeff;
}

// Chinese and Japanese are written without spaces, and a line may end after nearly every sign.
bool IsLikeAWord(char32_t character)
{
	return (character >= 0x2e80 && character < 0xa000) || (character >= 0xf900 && character < 0xfb00) ||
		   (character >= 0xff00 && character < 0xff61) || (character >= 0x20000 && character < 0x32000);
}

struct Letter
{
	TextGlyph Glyph;
	char32_t Character = 0;
	float Advance = 0;
	bool IsSpace = false;
	bool MayEndAfter = false;
};

} // namespace

TextLines SetText(
	std::string_view text, const TextLook& look, std::vector<std::shared_ptr<const Font>> fonts, float width)
{
	TextLines out;
	out.Fonts = std::move(fonts);
	const Font& first = *out.Fonts.front();
	const float height = look.LineHeight * look.Size, spacing = look.Spacing * look.Size / 100;
	const float toBaseline = (height + (first.Ascent() - first.Descent()) * look.Size) / 2;
	const auto endLine = [&](std::span<const Letter> letters)
	{
		TextLine line{static_cast<uint32_t>(out.Glyphs.size()), 0, 0, height * float(out.Lines.size()) + toBaseline};
		float x = 0;
		for (const Letter& letter : letters)
		{
			TextGlyph glyph = letter.Glyph;
			glyph.X = x;
			// In the middle of the room that the widest digit needs.
			if (look.HasEvenDigits && letter.Character >= U'0' && letter.Character <= U'9')
			{
				const Font& font = *out.Fonts[glyph.Font];
				glyph.X += (font.DigitAdvance() - font.AdvanceOf(glyph.Glyph)) * look.Size / 2;
			}
			x += letter.Advance;
			if (!letter.IsSpace)
			{
				out.Glyphs.push_back(glyph);
				line.Width = x - spacing;
			}
		}
		line.Count = static_cast<uint32_t>(out.Glyphs.size()) - line.First;
		out.Lines.push_back(line);
		out.Size.x = std::max(out.Size.x, line.Width);
	};

	text = text.substr(0, s_LongestText);
	std::vector<Letter> letters;
	const auto endParagraph = [&]
	{
		size_t begin = 0;
		do
		{
			float x = 0;
			size_t end = begin, lastPlace = begin;
			for (; end < letters.size(); end++)
			{
				const Letter& letter = letters[end];
				if (!letter.IsSpace && end > begin && x + letter.Advance - spacing > width * 1.00001f)
				{
					if (lastPlace > begin)
						end = lastPlace;
					break;
				}
				x += letter.Advance;
				if (letter.MayEndAfter)
					lastPlace = end + 1;
			}
			endLine(std::span(letters).subspan(begin, end - begin));
			begin = end;
		} while (begin < letters.size());
		letters.clear();
	};

	for (size_t at = 0; at < text.size();)
	{
		const size_t byte = at;
		const char32_t character = Next(text, at);
		if (character == U'\n')
		{
			endParagraph();
			continue;
		}
		if (character != 0x200b && IsUnseen(character))
			continue;
		Letter letter{.Character = character, .IsSpace = IsSpace(character)};
		letter.Glyph.Byte = static_cast<uint32_t>(byte);
		const char32_t drawn = character == U'\t' || character == 0xa0 ? U' ' : character;
		for (uint32_t i = 0; i < out.Fonts.size() && letter.Glyph.Glyph == 0; i++)
			if (const uint32_t glyph = out.Fonts[i]->GlyphOf(drawn))
			{
				letter.Glyph.Glyph = glyph;
				letter.Glyph.Font = i;
			}
		const Font& font = *out.Fonts[letter.Glyph.Font];
		letter.Advance = character == 0x200b ? 0 : font.AdvanceOf(letter.Glyph.Glyph) * look.Size + spacing;
		if (look.HasEvenDigits && character >= U'0' && character <= U'9')
			letter.Advance = font.DigitAdvance() * look.Size + spacing;
		if (character == U'\t')
			letter.Advance *= 4;
		letter.IsSpace |= character == 0xa0;
		letter.MayEndAfter =
			(letter.IsSpace && character != 0xa0) || character == U'-' || character == 0x2014 || IsLikeAWord(character);
		if (!letters.empty())
		{
			Letter& before = letters.back();
			if (IsLikeAWord(character))
				before.MayEndAfter = before.Character != 0xa0;
			if (before.Glyph.Font == letter.Glyph.Font)
				before.Advance += font.KerningOf(before.Glyph.Glyph, letter.Glyph.Glyph) * look.Size;
		}
		letters.push_back(letter);
	}
	endParagraph();
	out.Size.y = height * float(out.Lines.size());
	return out;
}

// --- the book ---

void TextBook::Refresh()
{
	if (const uint64_t revision = m_Assets.Revision(); revision != m_Revision)
	{
		m_Revision = revision;
		m_Fonts.clear();
		m_Texts.clear();
		m_Complained.clear();
	}
}

std::shared_ptr<const Font> TextBook::FontOf(AssetId id)
{
	Refresh();
	if (!id)
		id = BuiltInFont("Inter");
	if (const auto found = m_Fonts.find(id); found != m_Fonts.end())
		return found->second;
	Result<std::shared_ptr<const Font>> font = m_Assets.Load<Font>(id);
	if (!font && m_Complained.insert(id).second)
		Log::Write(LogLevel::Warning, "Interface",
			std::format("a Font cannot be used, so Inter is taken: {}", font.GetError().Describe()));
	const std::shared_ptr<const Font> loaded = font ? font.Take() : FontOf({});
	return m_Fonts[id] = loaded;
}

std::shared_ptr<const TextLines> TextBook::Get(const Label& label, float width)
{
	Refresh();
	const float shown = label.Wraps ? std::max(width, 1.0f) : std::numeric_limits<float>::infinity();
	uint64_t key = HashText(label.Text);
	for (const uint64_t part : {label.Font.Value, uint64_t(std::bit_cast<uint32_t>(label.Size)),
			 uint64_t(std::bit_cast<uint32_t>(label.LineHeight)), uint64_t(std::bit_cast<uint32_t>(label.Spacing)),
			 uint64_t(std::bit_cast<uint32_t>(shown)), uint64_t(label.HasEvenDigits)})
		key = (key ^ part) * 0x9e3779b97f4a7c15ull ^ (key >> 29);

	Entry& entry = m_Texts[key];
	entry.LastUse = ++m_Uses;
	if (entry.Lines)
		return entry.Lines;
	std::vector<std::shared_ptr<const Font>> fonts = {FontOf(label.Font)};
	if (const std::shared_ptr<const Font> inter = FontOf({}); inter != fonts.front())
		fonts.push_back(inter);
	std::shared_ptr<const TextLines> lines = std::make_shared<const TextLines>(SetText(
		label.Text, {label.Size, label.LineHeight, label.Spacing, label.HasEvenDigits}, std::move(fonts), shown));
	entry.Lines = lines;
	// A number that counts is another text each time: what nobody has asked for in a long time goes.
	constexpr size_t Many = 2048;
	if (m_Texts.size() > Many && m_Uses > m_LastCleaned + Many)
	{
		std::erase_if(m_Texts, [&](const auto& text) { return text.second.LastUse + 4 * Many < m_Uses; });
		m_LastCleaned = m_Uses;
	}
	return lines;
}

} // namespace Engine
