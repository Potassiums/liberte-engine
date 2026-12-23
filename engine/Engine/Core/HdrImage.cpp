#include "Engine/Core/HdrImage.h"

#include "Engine/Core/Text.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <string>
#include <string_view>

namespace Engine
{
namespace
{

constexpr uint32_t MostSide = 16384;

using Rgbe = std::array<uint8_t, 4>; // Three numbers that share an exponent.

class Reader
{
public:
	explicit Reader(std::span<const std::byte> bytes)
		: m_Bytes(bytes)
	{
	}
	bool Has(size_t count) const { return m_Bytes.size() - m_At >= count; }
	uint8_t Next() { return uint8_t(m_Bytes[m_At++]); }
	uint8_t Peek(size_t ahead) const { return uint8_t(m_Bytes[m_At + ahead]); }
	std::string_view Line()
	{
		const size_t begin = m_At;
		while (m_At < m_Bytes.size() && m_Bytes[m_At] != std::byte('\n'))
			m_At++;
		const std::string_view line(reinterpret_cast<const char*>(m_Bytes.data()) + begin, m_At - begin);
		m_At += m_At < m_Bytes.size() ? 1 : 0;
		return line.ends_with('\r') ? line.substr(0, line.size() - 1) : line;
	}

private:
	std::span<const std::byte> m_Bytes;
	size_t m_At = 0;
};

// Each of the four channels by itself, as runs of the same number and as plain ones.
bool ReadPackedRow(Reader& reader, std::vector<Rgbe>& row)
{
	for (size_t channel = 0; channel < 4; channel++)
		for (size_t x = 0; x < row.size();)
		{
			if (!reader.Has(2))
				return false;
			const uint8_t code = reader.Next();
			const bool isRun = code > 128;
			const size_t count = isRun ? code - 128u : code;
			if (count == 0 || count > row.size() - x || !reader.Has(isRun ? 1 : count))
				return false;
			const uint8_t same = isRun ? reader.Next() : uint8_t(0);
			for (size_t i = 0; i < count; i++)
				row[x++][channel] = isRun ? same : reader.Next();
		}
	return true;
}

// Whole pixels; three ones and a count repeat the last, and several of these make a larger count together.
bool ReadPlainRow(Reader& reader, std::vector<Rgbe>& row)
{
	int shift = 0;
	for (size_t x = 0; x < row.size();)
	{
		if (!reader.Has(4))
			return false;
		Rgbe pixel;
		for (uint8_t& number : pixel)
			number = reader.Next();
		if (pixel[0] != 1 || pixel[1] != 1 || pixel[2] != 1)
		{
			row[x++] = pixel;
			shift = 0;
			continue;
		}
		const size_t count = size_t(pixel[3]) << shift;
		if (x == 0 || shift > 24 || count > row.size() - x)
			return false;
		std::fill_n(row.begin() + static_cast<std::ptrdiff_t>(x), count, row[x - 1]);
		x += count;
		shift += 8;
	}
	return true;
}

std::optional<uint32_t> ParseSide(std::string_view text)
{
	uint32_t side = 0;
	const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), side);
	if (error != std::errc() || end != text.data() + text.size() || side == 0 || side > MostSide)
		return {};
	return side;
}

} // namespace

Result<HdrImage> DecodeHdr(std::span<const std::byte> bytes)
{
	Reader reader(bytes);
	if (!reader.Line().starts_with("#?"))
		return Error{"this is not a Radiance picture (.hdr)"};
	double exposure = 1;
	for (std::string_view line = reader.Line(); !line.empty(); line = reader.Line())
	{
		if (line.starts_with("FORMAT=") && line != "FORMAT=32-bit_rle_rgbe")
			return Error{std::format("the picture has the format {}; only 32-bit_rle_rgbe is supported",
				FindInvalidUtf8(line) ? "?" : line.substr(7))};
		if (line.starts_with("EXPOSURE="))
			if (const std::optional<double> value = ParseReal(line.substr(9)); value && *value > 0)
				exposure *= *value;
	}

	// "-Y 512 +X 1024": rows from the top, each from the left. Hardly any file is written another way.
	const std::string_view size = reader.Line();
	const size_t second = size.find(" +X ");
	const std::optional<uint32_t> height = size.starts_with("-Y ") && second != std::string_view::npos
											   ? ParseSide(size.substr(3, second - 3))
											   : std::nullopt;
	const std::optional<uint32_t> width = height ? ParseSide(size.substr(second + 4)) : std::nullopt;
	if (!width)
		return Error{"the picture's size is damaged or not supported: it has to be \"-Y height +X width\", at most "
					 "16384 pixels a side"};
	// The shortest a row can be: runs of 127 pixels, two bytes for each, or a few bytes that repeat the last pixel.
	if (!reader.Has(size_t(*height) * 4))
		return Error{"the picture is cut short"};

	HdrImage image(*width, *height);
	std::vector<Rgbe> row(*width);
	for (uint32_t y = 0; y < *height; y++)
	{
		const bool isPacked = *width >= 8 && *width < 32768 && reader.Has(4) && reader.Peek(0) == 2 &&
							  reader.Peek(1) == 2 && (reader.Peek(2) << 8 | reader.Peek(3)) == int(*width);
		if (isPacked)
			for (int i = 0; i < 4; i++)
				reader.Next();
		if (!(isPacked ? ReadPackedRow(reader, row) : ReadPlainRow(reader, row)))
			return Error{std::format("the picture is damaged or cut short, in row {} of {}", y + 1, *height)};
		for (uint32_t x = 0; x < *width; x++)
			for (int channel = 0; channel < 3; channel++)
				image.At(x, y)[channel] =
					row[x][3] == 0 ? 0.0f : static_cast<float>(std::ldexp(row[x][channel] / exposure, row[x][3] - 136));
	}
	// An exposure close to nothing would make numbers that are none.
	if (!std::ranges::all_of(image.Pixels, [](float number) { return std::isfinite(number); }))
		return Error{"the picture has numbers that are too large"};
	return image;
}

std::vector<std::byte> EncodeHdr(const HdrImage& image)
{
	std::vector<std::byte> out;
	for (const char c : std::format("#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y {} +X {}\n", image.Height, image.Width))
		out.push_back(std::byte(c));
	for (size_t i = 0; i < image.Pixels.size(); i += 3)
	{
		const float* rgb = &image.Pixels[i];
		int exponent = 0;
		const float most = std::max({rgb[0], rgb[1], rgb[2]});
		static_cast<void>(std::frexp(most, &exponent));
		// Three ones would be read as a run; no pixel this makes has them, since the largest number is at least 128.
		for (int channel = 0; channel < 3; channel++)
			out.push_back(std::byte(
				most < 1e-32f ? 0 : std::clamp(int(std::ldexp(std::max(rgb[channel], 0.0f), 8 - exponent)), 0, 255)));
		out.push_back(std::byte(most < 1e-32f ? 0 : exponent + 128));
	}
	return out;
}

} // namespace Engine
