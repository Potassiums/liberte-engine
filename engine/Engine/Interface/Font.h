#pragma once
// A font as an asset: a TrueType file, read by our own code, because it is a file from anywhere. Whatever is in it,
// nothing is read outside of it, and what it says about itself is checked before memory is taken for it.
//
// All measures are in sizes of the letters: 1 is what Label.Size is set to.
#include "Engine/Assets/Asset.h"
#include "Engine/Math/Math.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace Engine
{

struct GlyphCurve // A piece of an outline, from one end past the middle to the other. Down is positive.
{
	vec2 From{0.0f};
	vec2 Middle{0.0f};
	vec2 To{0.0f};
	bool IsLine = false;
};

class Font
{
public:
	static constexpr const char* s_AssetKind = "Font";

	// The message of an error goes on after the file's name.
	static Result<Font> Parse(std::vector<std::byte> bytes);

	const std::string& Name() const { return m_Name; } // "Inter SemiBold". Empty: it does not say.
	float Ascent() const { return m_Ascent; }          // From the line the letters stand on upwards,
	float Descent() const { return m_Descent; }        // and downwards. Both are positive.
	float CapHeight() const { return m_CapHeight; }
	uint32_t GlyphCount() const { return m_GlyphCount; }

	uint32_t GlyphOf(char32_t character) const; // 0: it has none for that.
	float AdvanceOf(uint32_t glyph) const;
	float KerningOf(uint32_t left, uint32_t right) const; // What comes to the left one's advance before the right one.
	float DigitAdvance() const { return m_DigitAdvance; } // Of the widest digit.
	std::vector<GlyphCurve> OutlineOf(uint32_t glyph) const; // Empty for a space.

private:
	struct Table // A part of the file, from which can be read at any place: outside of it there are zeros.
	{
		const std::vector<std::byte>* Bytes = nullptr;
		size_t First = 0;
		size_t Size = 0;

		uint8_t U8(size_t at) const { return at < Size ? static_cast<uint8_t>((*Bytes)[First + at]) : uint8_t(0); }
		uint16_t U16(size_t at) const { return static_cast<uint16_t>(U8(at) << 8 | U8(at + 1)); }
		int16_t I16(size_t at) const { return static_cast<int16_t>(U16(at)); }
		uint32_t U32(size_t at) const { return static_cast<uint32_t>(U16(at)) << 16 | U16(at + 2); }
		Table From(size_t at) const { return at < Size ? Table{Bytes, First + at, Size - at} : Table{Bytes, 0, 0}; }
		Table Part(size_t at, size_t size) const;
	};
	// What a table is, without the bytes: a Font is moved, and they are somewhere else then.
	struct Place
	{
		size_t First = 0;
		size_t Size = 0;
	};
	struct PairList // Of GPOS: where a table of pairs lies in it.
	{
		std::vector<uint32_t> Subtables;
	};
	struct Budget // What one glyph may consist of at most.
	{
		int Points = 20000;
		int Parts = 256;
	};
	struct Placing // Of a part of a glyph.
	{
		vec2 X{1, 0};
		vec2 Y{0, 1};
		vec2 At{0.0f};
		vec2 operator()(vec2 point) const { return X * point.x + Y * point.y + At; }
	};

	Table At(const Place& place) const { return {&m_Bytes, place.First, place.Size}; }
	Result<void> ReadCharacters(const Table& map);
	void ReadName(const Table& names);
	void ReadPairs(const Table& positions);
	void AddOutline(
		uint32_t glyph, const Placing& placing, int depth, Budget& budget, std::vector<GlyphCurve>& out) const;
	static int CoverageOf(const Table& coverage, uint32_t glyph); // -1: it is not in it.
	static uint32_t ClassOf(const Table& classes, uint32_t glyph);

	std::vector<std::byte> m_Bytes;
	Place m_Metrics, m_Locations, m_Outlines, m_Kern, m_Positions;
	std::string m_Name;
	float m_Unit = 1; // How large one of the file's own units is.
	float m_Ascent = 0;
	float m_Descent = 0;
	float m_CapHeight = 0;
	float m_DigitAdvance = 0;
	uint32_t m_GlyphCount = 0;
	uint32_t m_WidthCount = 0; // From there on all are as wide as the last.
	bool m_HasLongLocations = false;
	std::vector<std::pair<char32_t, uint16_t>> m_Characters; // Sorted.
	std::vector<PairList> m_Pairs;
};

AssetImporter MakeFontImporter(); // .ttf, and .otf, to say what is wrong with it.

} // namespace Engine
