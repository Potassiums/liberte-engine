#pragma once
// Letters as pixels on the graphics card. Each is made when a text needs it in a new size, and kept for as long as it
// is used.
#include "Engine/Interface/Font.h"
#include "Engine/Render/Passes.h"

#include <memory>
#include <unordered_map>

namespace Engine
{

struct GlyphOnCard
{
	ivec2 Corner{0};    // Its upper left one, in pixels from where the letter begins on its line.
	uvec2 Size{0};      // 0, 0: there is nothing to see.
	uint32_t First = 0; // Where its pixels begin in the buffer: a byte for each, row by row.
};

class GlyphStore
{
public:
	// Of a new picture. What was not used for the last few of them may be gone, so nothing may be asked for before it.
	void Begin();
	// `quarter`: how many quarters of a pixel to the right of a whole one it begins. Valid until the next Begin.
	GlyphOnCard Get(
		const std::shared_ptr<const Font>& font, uint32_t glyph, float size, uint32_t quarter = 0, float outline = 0);
	void Write(nvrhi::IDevice* device, nvrhi::ICommandList* commands); // What is new, to the card.
	nvrhi::IBuffer* Buffer() const { return m_Buffer; }                // There is one after the first Write.
	size_t Bytes() const { return m_Pixels.size(); }

	static constexpr size_t s_Plenty = size_t(8) << 20; // Only above that it is looked for what nobody needs.
	static constexpr uint64_t s_KeptPictures = 100;

private:
	struct Key
	{
		uint32_t Font = 0;
		uint32_t Glyph = 0;
		float Size = 0;
		float Outline = 0;
		uint32_t Quarter = 0;
		bool operator==(const Key&) const = default;
	};
	struct HashKey
	{
		size_t operator()(const Key& key) const;
	};
	struct Entry
	{
		GlyphOnCard Glyph;
		uint64_t LastUse = 0;
	};
	struct KnownFont // Held on to, so that no other one can lie at its address.
	{
		std::shared_ptr<const Font> Font;
		uint32_t Number = 0;
	};

	std::unordered_map<const Font*, KnownFont> m_Fonts;
	uint32_t m_NextFont = 0;
	std::unordered_map<Key, Entry, HashKey> m_Glyphs;
	std::vector<uint8_t> m_Pixels;
	size_t m_Written = 0; // So many of them are on the card.
	size_t m_Limit = s_Plenty;
	uint64_t m_Picture = 0;
	size_t m_Capacity = 0;
	nvrhi::BufferHandle m_Buffer;
};

} // namespace Engine
