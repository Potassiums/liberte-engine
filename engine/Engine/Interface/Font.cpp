#include "Engine/Interface/Font.h"

#include "Engine/Core/File.h"
#include "Engine/Core/Text.h"

#include <algorithm>
#include <bit>
#include <format>

namespace Engine
{

namespace
{

constexpr uint32_t Tag(const char (&name)[5])
{
	return uint32_t(uint8_t(name[0])) << 24 | uint32_t(uint8_t(name[1])) << 16 | uint32_t(uint8_t(name[2])) << 8 |
		   uint32_t(uint8_t(name[3]));
}

constexpr size_t MostBytes = size_t(64) << 20;
constexpr size_t MostCharacters = 300000;

} // namespace

Font::Table Font::Table::Part(size_t at, size_t size) const
{
	Table part = From(at);
	part.Size = std::min(part.Size, size);
	return part;
}

Result<Font> Font::Parse(std::vector<std::byte> bytes)
{
	Font font;
	font.m_Bytes = std::move(bytes);
	const Table file{&font.m_Bytes, 0, font.m_Bytes.size()};
	const uint32_t kind = file.U32(0);
	if (kind == Tag("OTTO"))
		return Error{
			"has PostScript outlines (as most .otf files), which are not read. Take the font as .ttf: most are "
			"offered as both"};
	if (kind == Tag("ttcf"))
		return Error{"is a collection of several fonts. Take one of them as a file of its own"};
	if (kind == Tag("wOFF") || kind == Tag("wOF2"))
		return Error{"is made for web pages. Take the font as .ttf"};
	if (kind != 0x00010000 && kind != Tag("true"))
		return Error{"is no TrueType font"};

	const auto find = [&](uint32_t tag) -> Place
	{
		const size_t count = file.U16(4);
		for (size_t i = 0; i < count; i++)
			if (const size_t entry = 12 + i * 16; file.U32(entry) == tag)
			{
				const Table table = file.Part(file.U32(entry + 8), file.U32(entry + 12));
				return {table.First, table.Size};
			}
		return {};
	};
	const Table head = font.At(find(Tag("head"))), most = font.At(find(Tag("maxp"))),
				across = font.At(find(Tag("hhea"))), windows = font.At(find(Tag("OS/2")));
	font.m_Metrics = find(Tag("hmtx"));
	font.m_Locations = find(Tag("loca"));
	font.m_Outlines = find(Tag("glyf"));
	font.m_Kern = find(Tag("kern"));
	font.m_Positions = find(Tag("GPOS"));
	if (!head.Size || !most.Size || !across.Size || !font.m_Metrics.Size || !font.m_Locations.Size)
		return Error{"is damaged: a part that every font needs is missing"};

	const uint16_t units = head.U16(18);
	if (units < 16 || units > 16384)
		return Error{
			std::format("is damaged: it has {} units to a letter's size, and 16 to 16384 are possible", units)};
	font.m_Unit = 1.0f / units;
	font.m_HasLongLocations = head.U16(50) != 0;
	font.m_GlyphCount =
		static_cast<uint32_t>(std::min<size_t>(most.U16(4), font.m_Locations.Size / (font.m_HasLongLocations ? 4 : 2)));
	font.m_WidthCount = static_cast<uint32_t>(std::min<size_t>(across.U16(34), font.m_Metrics.Size / 4));
	if (font.m_GlyphCount == 0 || font.m_WidthCount == 0)
		return Error{"is damaged: it has no letters"};

	int ascent = across.I16(4), descent = across.I16(6);
	if (ascent - descent <= 0)
	{
		ascent = windows.I16(68);
		descent = windows.I16(70);
	}
	if (ascent - descent <= 0 || ascent - descent > units * 10)
	{
		ascent = units * 4 / 5;
		descent = -units / 5;
	}
	font.m_Ascent = float(ascent) * font.m_Unit;
	font.m_Descent = float(-descent) * font.m_Unit;

	if (const Result<void> read = font.ReadCharacters(font.At(find(Tag("cmap")))); !read)
		return read.GetError();
	font.ReadName(font.At(find(Tag("name"))));
	font.ReadPairs(font.At(font.m_Positions));
	for (char32_t digit = U'0'; digit <= U'9'; digit++)
		font.m_DigitAdvance = std::max(font.m_DigitAdvance, font.AdvanceOf(font.GlyphOf(digit)));
	for (const GlyphCurve& curve : font.OutlineOf(font.GlyphOf(U'H')))
		font.m_CapHeight = std::max(font.m_CapHeight, -std::min(curve.From.y, curve.To.y));
	if (font.m_CapHeight <= 0)
		font.m_CapHeight = font.m_Ascent * 0.75f;
	return font;
}

// --- which glyph is for which character ---

Result<void> Font::ReadCharacters(const Table& map)
{
	// The one that knows most characters: first those for all of Unicode.
	Table best{&m_Bytes, 0, 0};
	int bestRank = 0;
	const size_t count = map.U16(2);
	for (size_t i = 0; i < count; i++)
	{
		const uint16_t platform = map.U16(4 + i * 8), encoding = map.U16(6 + i * 8);
		const Table table = map.From(map.U32(8 + i * 8));
		const uint16_t format = table.U16(0);
		int rank = 0;
		if (format == 12 && (platform == 0 || (platform == 3 && encoding == 10)))
			rank = 3;
		else if (format == 4 && (platform == 0 || (platform == 3 && encoding == 1)))
			rank = 2;
		else if (format == 4 && platform == 3 && encoding == 0)
			rank = 1; // Of a font of signs.
		if (rank > bestRank)
		{
			best = table;
			bestRank = rank;
		}
	}
	if (bestRank == 0)
		return Error{"does not say which letter is which, in no way that is read"};

	const auto add = [&](uint32_t character, uint32_t glyph)
	{
		if (glyph != 0 && glyph < m_GlyphCount && m_Characters.size() < MostCharacters)
			m_Characters.emplace_back(static_cast<char32_t>(character), static_cast<uint16_t>(glyph));
	};
	if (bestRank == 3)
	{
		const size_t groups = std::min<size_t>(best.U32(12), best.Size / 12);
		for (size_t i = 0; i < groups; i++)
		{
			const Table group = best.From(16 + i * 12);
			const uint32_t first = group.U32(0), last = std::min(group.U32(4), 0x10ffffu), glyph = group.U32(8);
			// There are not more than so many glyphs, whatever it says.
			for (uint32_t j = 0; first + j <= last && first + j >= first && j < m_GlyphCount; j++)
				add(first + j, glyph + j);
			if (m_Characters.size() >= MostCharacters)
				break;
		}
	}
	else
	{
		const size_t segments = best.U16(6) / 2;
		const size_t ends = 14, starts = ends + segments * 2 + 2, deltas = starts + segments * 2,
					 offsets = deltas + segments * 2;
		for (size_t i = 0; i < segments; i++)
		{
			const uint32_t first = best.U16(starts + i * 2), last = best.U16(ends + i * 2);
			const uint16_t delta = best.U16(deltas + i * 2), offset = best.U16(offsets + i * 2);
			for (uint32_t character = first; character <= last && character != 0xffff; character++)
			{
				uint16_t glyph = static_cast<uint16_t>(character + delta);
				if (offset != 0)
				{
					glyph = best.U16(offsets + i * 2 + offset + (character - first) * 2);
					if (glyph != 0)
						glyph = static_cast<uint16_t>(glyph + delta);
				}
				// Signs lie in a corner of their own, and people type letters to get them.
				add(bestRank == 1 && character >= 0xf000 && character <= 0xf0ff ? character - 0xf000 : character,
					glyph);
			}
			if (m_Characters.size() >= MostCharacters)
				break;
		}
	}
	std::ranges::stable_sort(m_Characters, {}, &std::pair<char32_t, uint16_t>::first);
	const auto rest = std::ranges::unique(m_Characters, {}, &std::pair<char32_t, uint16_t>::first);
	m_Characters.erase(rest.begin(), rest.end());
	if (m_Characters.empty())
		return Error{"is damaged: it has no letters"};
	return {};
}

uint32_t Font::GlyphOf(char32_t character) const
{
	const auto found = std::ranges::lower_bound(m_Characters, character, {}, &std::pair<char32_t, uint16_t>::first);
	return found != m_Characters.end() && found->first == character ? found->second : 0;
}

float Font::AdvanceOf(uint32_t glyph) const
{
	return float(At(m_Metrics).U16(size_t(std::min(glyph, m_WidthCount - 1)) * 4)) * m_Unit;
}

void Font::ReadName(const Table& names)
{
	const Table texts = names.From(names.U16(4));
	const size_t count = names.U16(2);
	std::string family, whole;
	for (size_t i = 0; i < count; i++)
	{
		const Table entry = names.From(6 + i * 12);
		if (entry.U16(0) != 3 || (entry.U16(4) & 0x3ff) != 9) // Windows, any English.
			continue;
		std::string* text = entry.U16(6) == 4 ? &whole : entry.U16(6) == 1 ? &family : nullptr;
		if (!text || !text->empty())
			continue;
		const Table letters = texts.Part(entry.U16(10), std::min<size_t>(entry.U16(8), 200));
		for (size_t at = 0; at + 1 < letters.Size; at += 2)
			if (const uint16_t letter = letters.U16(at); letter >= 32 && (letter < 0xd800 || letter > 0xdfff))
				AppendUtf8(*text, letter);
	}
	m_Name = whole.empty() ? family : whole;
}

// --- letters that come closer to each other ---

int Font::CoverageOf(const Table& coverage, uint32_t glyph)
{
	const size_t count = coverage.U16(2);
	const bool hasRanges = coverage.U16(0) == 2;
	size_t low = 0, high = count;
	while (low < high)
	{
		const size_t middle = (low + high) / 2;
		if (hasRanges)
		{
			const size_t entry = 4 + middle * 6;
			if (glyph < coverage.U16(entry))
				high = middle;
			else if (glyph > coverage.U16(entry + 2))
				low = middle + 1;
			else
				return static_cast<int>(coverage.U16(entry + 4) + glyph - coverage.U16(entry));
		}
		else if (const uint32_t at = coverage.U16(4 + middle * 2); at == glyph)
			return static_cast<int>(middle);
		else if (at < glyph)
			low = middle + 1;
		else
			high = middle;
	}
	return -1;
}

uint32_t Font::ClassOf(const Table& classes, uint32_t glyph)
{
	if (classes.U16(0) == 1)
	{
		const uint32_t first = classes.U16(2), count = classes.U16(4);
		return glyph >= first && glyph - first < count ? classes.U16(6 + size_t(glyph - first) * 2) : 0u;
	}
	size_t low = 0, high = classes.U16(2);
	while (low < high)
	{
		const size_t middle = (low + high) / 2, entry = 4 + middle * 6;
		if (glyph < classes.U16(entry))
			high = middle;
		else if (glyph > classes.U16(entry + 2))
			low = middle + 1;
		else
			return classes.U16(entry + 4);
	}
	return 0;
}

void Font::ReadPairs(const Table& positions)
{
	if (!positions.Size)
		return;
	const Table features = positions.From(positions.U16(6)), lookups = positions.From(positions.U16(8));
	std::vector<uint16_t> wanted;
	const size_t count = features.U16(0);
	for (size_t i = 0; i < count; i++)
	{
		if (features.U32(2 + i * 6) != Tag("kern"))
			continue;
		const Table feature = features.From(features.U16(2 + i * 6 + 4));
		const size_t uses = feature.U16(2);
		for (size_t j = 0; j < uses && j < 64; j++)
			if (const uint16_t lookup = feature.U16(4 + j * 2); std::ranges::find(wanted, lookup) == wanted.end())
				wanted.push_back(lookup);
		if (wanted.size() > 256)
			break;
	}
	std::ranges::sort(wanted);
	for (const uint16_t number : wanted)
	{
		if (number >= lookups.U16(0))
			continue;
		const Table lookup = lookups.From(lookups.U16(2 + size_t(number) * 2));
		const uint16_t kind = lookup.U16(0);
		PairList pairs;
		for (size_t i = 0; i < std::min<size_t>(lookup.U16(4), 4096); i++)
		{
			Table subtable = lookup.From(lookup.U16(6 + i * 2));
			uint16_t inner = kind;
			if (kind == 9) // It lies farther away than such a number reaches.
			{
				inner = subtable.U16(2);
				subtable = subtable.From(subtable.U32(4));
			}
			if (inner == 2 && subtable.Size)
				pairs.Subtables.push_back(static_cast<uint32_t>(subtable.First - positions.First));
		}
		if (!pairs.Subtables.empty())
			m_Pairs.push_back(std::move(pairs));
	}
}

float Font::KerningOf(uint32_t left, uint32_t right) const
{
	if (left == 0 || right == 0)
		return 0;
	const Table positions = At(m_Positions);
	int sum = 0;
	for (const PairList& pairs : m_Pairs)
		for (const uint32_t at : pairs.Subtables)
		{
			const Table table = positions.From(at);
			const int covered = CoverageOf(table.From(table.U16(2)), left);
			if (covered < 0)
				continue;
			const uint16_t first = table.U16(4), second = table.U16(6);
			const size_t sizes[] = {
				size_t(std::popcount(first)) * 2, size_t(std::popcount(second)) * 2}; // Of what is said about each.
			// Of the first glyph only how far the next is away from it counts, which comes after its place.
			const size_t advance = size_t(std::popcount(uint16_t(first & 3))) * 2;
			const bool hasAdvance = (first & 4) != 0;
			if (table.U16(0) == 1)
			{
				const Table set = table.From(table.U16(10 + size_t(covered) * 2));
				const size_t entry = 2 + sizes[0] + sizes[1];
				size_t low = 0, high = set.U16(0);
				bool isFound = false;
				while (low < high && !isFound)
				{
					const size_t middle = (low + high) / 2;
					const uint32_t glyph = set.U16(2 + middle * entry);
					if (glyph == right)
					{
						sum += hasAdvance ? set.I16(2 + middle * entry + 2 + advance) : 0;
						isFound = true;
					}
					else if (glyph < right)
						low = middle + 1;
					else
						high = middle;
				}
				if (isFound)
					break;
			}
			else if (table.U16(0) == 2)
			{
				const uint32_t one = ClassOf(table.From(table.U16(8)), left),
							   other = ClassOf(table.From(table.U16(10)), right);
				if (one >= table.U16(12) || other >= table.U16(14))
					continue;
				const size_t entry = sizes[0] + sizes[1];
				sum += hasAdvance ? table.I16(16 + (size_t(one) * table.U16(14) + other) * entry + advance) : 0;
				break;
			}
		}
	if (!m_Pairs.empty())
		return float(sum) * m_Unit;

	const Table kern = At(m_Kern);
	if (kern.Size && kern.U16(0) == 0 && kern.U16(2) > 0 && (kern.U16(8) >> 8) == 0 && (kern.U16(8) & 1))
	{
		const Table table = kern.From(4);
		const uint32_t wanted = left << 16 | right;
		size_t low = 0, high = table.U16(6);
		while (low < high)
		{
			const size_t middle = (low + high) / 2, entry = 14 + middle * 6;
			if (const uint32_t pair = table.U32(entry); pair == wanted)
				return float(table.I16(entry + 4)) * m_Unit;
			else if (pair < wanted)
				low = middle + 1;
			else
				high = middle;
		}
	}
	return 0;
}

// --- outlines ---

std::vector<GlyphCurve> Font::OutlineOf(uint32_t glyph) const
{
	std::vector<GlyphCurve> curves;
	Budget budget;
	Placing placing;
	placing.X = vec2(m_Unit, 0);
	placing.Y = vec2(0, -m_Unit); // In the file up is positive.
	AddOutline(glyph, placing, 0, budget, curves);
	return curves;
}

void Font::AddOutline(
	uint32_t glyph, const Placing& placing, int depth, Budget& budget, std::vector<GlyphCurve>& out) const
{
	constexpr int Deepest = 6;
	if (glyph >= m_GlyphCount || depth > Deepest || budget.Parts-- <= 0)
		return;
	const Table locations = At(m_Locations);
	const auto place = [&](size_t number) -> size_t
	{ return m_HasLongLocations ? locations.U32(number * 4) : size_t(locations.U16(number * 2)) * 2; };
	const size_t first = place(glyph), end = place(size_t(glyph) + 1);
	// The last one has no end in a file that was cut off.
	const Table data = end > first ? At(m_Outlines).Part(first, end - first) : Table{&m_Bytes, 0, 0};
	if (data.Size < 10)
		return;
	const int contours = data.I16(0);

	if (contours < 0) // It is put together of others.
	{
		size_t at = 10;
		uint16_t flags = 0;
		do
		{
			flags = data.U16(at);
			const uint32_t part = data.U16(at + 2);
			at += 4;
			Placing own;
			if (flags & 1)
			{
				own.At = vec2(data.I16(at), data.I16(at + 2));
				at += 4;
			}
			else
			{
				own.At = vec2(static_cast<int8_t>(data.U8(at)), static_cast<int8_t>(data.U8(at + 1)));
				at += 2;
			}
			if (!(flags & 2)) // Two of their points lie on each other, which nobody uses.
				own.At = vec2(0);
			const auto share = [&](size_t offset) { return float(data.I16(offset)) / 16384.0f; };
			if (flags & 0x08)
			{
				own.X.x = own.Y.y = share(at);
				at += 2;
			}
			else if (flags & 0x40)
			{
				own.X.x = share(at);
				own.Y.y = share(at + 2);
				at += 4;
			}
			else if (flags & 0x80)
			{
				own.X = vec2(share(at), share(at + 2));
				own.Y = vec2(share(at + 4), share(at + 6));
				at += 8;
			}
			Placing both;
			both.X = placing.X * own.X.x + placing.Y * own.X.y;
			both.Y = placing.X * own.Y.x + placing.Y * own.Y.y;
			both.At = placing(own.At);
			AddOutline(part, both, depth + 1, budget, out);
		} while ((flags & 0x20) && at < data.Size && budget.Parts > 0);
		return;
	}

	const size_t count = contours == 0 ? 0 : size_t(data.U16(10 + size_t(contours - 1) * 2)) + 1;
	budget.Points -= static_cast<int>(count);
	if (count == 0 || budget.Points < 0)
		return;
	size_t at = 10 + size_t(contours) * 2;
	at += 2 + data.U16(at); // What moves the points for small sizes on old screens.
	std::vector<uint8_t> flags(count);
	for (size_t i = 0; i < count;)
	{
		const uint8_t flag = data.U8(at++);
		size_t repeats = 1;
		if (flag & 8)
			repeats += data.U8(at++);
		for (; repeats > 0 && i < count; repeats--)
			flags[i++] = flag;
	}
	std::vector<vec2> points(count);
	for (const int axis : {0, 1})
	{
		const uint8_t isShort = axis == 0 ? 2 : 4, isSame = axis == 0 ? 16 : 32;
		int value = 0;
		for (size_t i = 0; i < count; i++)
		{
			if (flags[i] & isShort)
				value += (flags[i] & isSame) ? data.U8(at) : -data.U8(at);
			else if (!(flags[i] & isSame))
				value += data.I16(at);
			at += (flags[i] & isShort) ? 1 : (flags[i] & isSame) ? 0 : 2;
			points[i][axis] = float(value);
		}
	}

	size_t begin = 0;
	for (int contour = 0; contour < contours; contour++)
	{
		const size_t last = data.U16(10 + size_t(contour) * 2);
		if (last < begin || last >= count)
			return;
		const size_t length = last - begin + 1;
		const auto point = [&](size_t i) { return placing(points[begin + i % length]); };
		const auto isOn = [&](size_t i) { return (flags[begin + i % length] & 1) != 0; };
		// Between two points beside the line lies one on it that is not written down.
		size_t from = 0;
		while (from < length && !isOn(from))
			from++;
		vec2 start = from < length ? point(from) : (point(0) + point(length - 1)) * 0.5f;
		if (from == length)
			from = length - 1;
		vec2 here = start;
		for (size_t i = 1; i <= length && length > 1;)
		{
			if (isOn(from + i))
			{
				const vec2 to = point(from + i);
				out.push_back({here, (here + to) * 0.5f, to, true});
				here = to;
				i++;
				continue;
			}
			const vec2 middle = point(from + i);
			const bool isLast = i == length;
			const vec2 to = isLast               ? start
							: isOn(from + i + 1) ? point(from + i + 1)
												 : (middle + point(from + i + 1)) * 0.5f;
			out.push_back({here, middle, to, false});
			here = to;
			i += !isLast && isOn(from + i + 1) ? 2 : 1;
		}
		if (here != start)
			out.push_back({here, (here + start) * 0.5f, start, true});
		begin = last + 1;
	}
}

// --- the asset ---

namespace
{

class FontFile : public AssetFile
{
public:
	explicit FontFile(std::filesystem::path path)
		: m_Path(std::move(path))
	{
	}

	Result<std::shared_ptr<const void>> Read(const AssetPart*) override
	{
		std::error_code code;
		if (std::filesystem::file_size(m_Path, code) > MostBytes && !code)
			return Error{"is larger than 64 MB", PathToUtf8(m_Path)};
		Result<std::vector<std::byte>> bytes = ReadFile(m_Path);
		if (!bytes)
			return bytes.GetError();
		Result<Font> font = Font::Parse(bytes.Take());
		if (!font)
			return Error{font.GetError().Message, PathToUtf8(m_Path)};
		return std::shared_ptr<const void>(std::make_shared<const Font>(font.Take()));
	}

private:
	std::filesystem::path m_Path;
};

} // namespace

AssetImporter MakeFontImporter()
{
	return {.Kind = Font::s_AssetKind,
		.Extensions = {".ttf", ".otf"},
		.Open = [](const AssetSource& source) -> Result<std::unique_ptr<AssetFile>>
		{ return std::unique_ptr<AssetFile>(std::make_unique<FontFile>(source.Path)); }};
}

} // namespace Engine
