#include "Engine/Render/GlyphStore.h"

#include "Engine/Interface/GlyphPicture.h"

#include <algorithm>
#include <bit>

namespace Engine
{

size_t GlyphStore::HashKey::operator()(const Key& key) const
{
	uint64_t hash = uint64_t(key.Font) << 34 ^ uint64_t(key.Glyph) << 2 ^ key.Quarter;
	hash = (hash ^ std::bit_cast<uint32_t>(key.Size)) * 0x9e3779b97f4a7c15u;
	hash = (hash ^ hash >> 29 ^ std::bit_cast<uint32_t>(key.Outline)) * 0x9e3779b97f4a7c15u;
	return static_cast<size_t>(hash ^ hash >> 32);
}

void GlyphStore::Begin()
{
	m_Picture++;
	if (m_Pixels.size() <= m_Limit)
		return;
	const auto isOld = [&](const Entry& entry) { return entry.LastUse + s_KeptPictures < m_Picture; };
	std::erase_if(m_Glyphs, [&](const auto& glyph) { return isOld(glyph.second); });
	// The others move up to close the gaps, in their order.
	std::vector<Entry*> kept;
	for (auto& [key, entry] : m_Glyphs)
		kept.push_back(&entry);
	std::ranges::sort(kept, {}, [](const Entry* entry) { return entry->Glyph.First; });
	size_t end = 0;
	for (Entry* entry : kept)
	{
		const size_t size = size_t(entry->Glyph.Size.x) * entry->Glyph.Size.y;
		std::copy_n(m_Pixels.begin() + entry->Glyph.First, size, m_Pixels.begin() + static_cast<ptrdiff_t>(end));
		entry->Glyph.First = static_cast<uint32_t>(end);
		end += size;
	}
	m_Pixels.resize(end);
	m_Written = 0;
	m_Limit = std::max(s_Plenty, end * 2);
	std::erase_if(m_Fonts,
		[&](const auto& font)
		{
			return std::ranges::none_of(
				m_Glyphs, [&](const auto& glyph) { return glyph.first.Font == font.second.Number; });
		});
}

GlyphOnCard GlyphStore::Get(
	const std::shared_ptr<const Font>& font, uint32_t glyph, float size, uint32_t quarter, float outline)
{
	KnownFont& known = m_Fonts[font.get()];
	if (!known.Font)
		known = {font, m_NextFont++};
	Entry& entry = m_Glyphs[{known.Number, glyph, size, outline, quarter}];
	if (entry.LastUse == 0)
	{
		const GlyphPicture picture =
			DrawGlyph(font->OutlineOf(glyph), size, vec2(static_cast<float>(quarter) / 4, 0), outline);
		if (m_Pixels.size() + picture.Pixels.size() < size_t(1) << 30) // More than any card would take.
		{
			entry.Glyph = {picture.Corner, picture.Size, static_cast<uint32_t>(m_Pixels.size())};
			m_Pixels.insert(m_Pixels.end(), picture.Pixels.begin(), picture.Pixels.end());
		}
	}
	entry.LastUse = m_Picture;
	return entry.Glyph;
}

void GlyphStore::Write(nvrhi::IDevice* device, nvrhi::ICommandList* commands)
{
	if (!m_Buffer || m_Pixels.size() > m_Capacity)
	{
		m_Capacity = std::bit_ceil(std::max(m_Pixels.size(), size_t(1) << 18));
		m_Buffer = device->createBuffer(nvrhi::BufferDesc()
				.setByteSize(m_Capacity)
				.setStructStride(sizeof(uint32_t))
				.setDebugName("Letters")
				.enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource));
		m_Written = 0;
	}
	if (m_Written == m_Pixels.size())
		return;
	// In whole numbers of four bytes, of which the first and the last may be there in part.
	const size_t first = m_Written / 4 * 4;
	std::vector<uint8_t> bytes(m_Pixels.begin() + static_cast<ptrdiff_t>(first), m_Pixels.end());
	bytes.resize((bytes.size() + 3) / 4 * 4);
	commands->writeBuffer(m_Buffer, bytes.data(), bytes.size(), first);
	m_Written = m_Pixels.size();
}

} // namespace Engine
