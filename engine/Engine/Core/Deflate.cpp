#include "Engine/Core/Deflate.h"

#include <algorithm>
#include <array>

namespace Engine
{
namespace
{

constexpr int MostCodeBits = 15;
constexpr size_t WindowSize = 32768;
constexpr size_t ShortestMatch = 3, LongestMatch = 258;

constexpr std::array<uint16_t, 29> LengthBase = {
	3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr std::array<uint8_t, 29> LengthBits = {
	0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr std::array<uint16_t, 30> DistanceBase = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385,
	513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr std::array<uint8_t, 30> DistanceBits = {
	0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

// --- reading ---

class BitReader
{
public:
	explicit BitReader(std::span<const std::byte> bytes)
		: m_Bytes(bytes)
	{
	}

	uint32_t Take(int count)
	{
		while (m_Held < count)
		{
			if (m_At < m_Bytes.size())
				m_Bits |= uint64_t(m_Bytes[m_At]) << m_Held;
			else
				m_PastEnd = true;
			++m_At;
			m_Held += 8;
		}
		const uint32_t value = uint32_t(m_Bits & ((uint64_t(1) << count) - 1));
		m_Bits >>= count;
		m_Held -= count;
		return value;
	}
	void ToByte()
	{
		m_Bits >>= m_Held % 8;
		m_Held -= m_Held % 8;
	}
	bool PastEnd() const { return m_PastEnd; }

private:
	std::span<const std::byte> m_Bytes;
	size_t m_At = 0;
	uint64_t m_Bits = 0;
	int m_Held = 0;
	bool m_PastEnd = false;
};

// A canonical Huffman code, read a bit at a time by how many codes there are of each length.
class HuffmanCode
{
public:
	// False: the lengths ask for more codes than there can be.
	bool Build(std::span<const uint8_t> lengths)
	{
		m_Count = {};
		for (const uint8_t length : lengths)
			++m_Count[length];
		m_Count[0] = 0;
		int left = 1;
		for (int length = 1; length <= MostCodeBits; ++length)
		{
			left = left * 2 - m_Count[size_t(length)];
			if (left < 0)
				return false;
		}
		std::array<uint16_t, MostCodeBits + 2> first{};
		for (size_t length = 1; length <= MostCodeBits; ++length)
			first[length + 1] = uint16_t(first[length] + m_Count[length]);
		m_Symbols.assign(lengths.size(), 0);
		for (size_t symbol = 0; symbol < lengths.size(); ++symbol)
			if (lengths[symbol])
				m_Symbols[first[lengths[symbol]]++] = uint16_t(symbol);
		return true;
	}
	// -1: no code begins like this.
	int Read(BitReader& reader) const
	{
		int code = 0, first = 0, index = 0;
		for (size_t length = 1; length <= MostCodeBits; ++length)
		{
			code |= int(reader.Take(1));
			const int count = m_Count[length];
			if (code - count < first)
				return m_Symbols[size_t(index + code - first)];
			index += count;
			first = (first + count) * 2;
			code *= 2;
		}
		return -1;
	}

private:
	std::array<uint16_t, MostCodeBits + 1> m_Count{};
	std::vector<uint16_t> m_Symbols;
};

bool ReadCodes(BitReader& reader, HuffmanCode& literals, HuffmanCode& distances)
{
	constexpr std::array<uint8_t, 19> Order = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
	const size_t literalCount = reader.Take(5) + 257, distanceCount = reader.Take(5) + 1,
				 lengthCount = reader.Take(4) + 4;
	if (literalCount > 286 || distanceCount > 30)
		return false;
	std::array<uint8_t, 19> codeLengths{};
	for (size_t i = 0; i < lengthCount; ++i)
		codeLengths[Order[i]] = uint8_t(reader.Take(3));
	HuffmanCode lengthCode;
	if (!lengthCode.Build(codeLengths))
		return false;

	std::array<uint8_t, 286 + 30> lengths{};
	for (size_t i = 0; i < literalCount + distanceCount;)
	{
		const int symbol = lengthCode.Read(reader);
		if (symbol < 0 || reader.PastEnd())
			return false;
		if (symbol < 16)
		{
			lengths[i++] = uint8_t(symbol);
			continue;
		}
		if (symbol == 16 && i == 0)
			return false;
		const uint8_t value = symbol == 16 ? lengths[i - 1] : uint8_t(0);
		const size_t times = symbol == 16   ? 3 + reader.Take(2)
							 : symbol == 17 ? 3 + reader.Take(3)
											: 11 + reader.Take(7);
		if (i + times > literalCount + distanceCount)
			return false;
		std::fill_n(lengths.begin() + ptrdiff_t(i), times, value);
		i += times;
	}
	return literals.Build(std::span(lengths).first(literalCount)) &&
		   distances.Build(std::span(lengths).subspan(literalCount, distanceCount));
}

void FixedCodes(HuffmanCode& literals, HuffmanCode& distances)
{
	std::array<uint8_t, 288> lengths{};
	for (size_t i = 0; i < lengths.size(); ++i)
		lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
	literals.Build(lengths);
	std::array<uint8_t, 30> distanceLengths{};
	distanceLengths.fill(5);
	distances.Build(distanceLengths);
}

// --- writing ---

class BitWriter
{
public:
	void Put(uint32_t value, int count)
	{
		m_Bits |= uint64_t(value) << m_Held;
		m_Held += count;
		while (m_Held >= 8)
		{
			Bytes.push_back(std::byte(m_Bits & 0xff));
			m_Bits >>= 8;
			m_Held -= 8;
		}
	}
	// Huffman codes go in from their highest bit.
	void PutCode(uint32_t code, int count)
	{
		uint32_t turned = 0;
		for (int i = 0; i < count; ++i)
			turned |= ((code >> i) & 1) << (count - 1 - i);
		Put(turned, count);
	}
	void Finish()
	{
		if (m_Held > 0)
			Put(0, 8 - m_Held);
	}
	std::vector<std::byte> Bytes;

private:
	uint64_t m_Bits = 0;
	int m_Held = 0;
};

void PutFixedLiteral(BitWriter& writer, uint32_t symbol)
{
	if (symbol < 144)
		writer.PutCode(0x30 + symbol, 8);
	else if (symbol < 256)
		writer.PutCode(0x190 + symbol - 144, 9);
	else if (symbol < 280)
		writer.PutCode(symbol - 256, 7);
	else
		writer.PutCode(0xc0 + symbol - 280, 8);
}

template <size_t Count>
size_t LastNotAbove(const std::array<uint16_t, Count>& bases, size_t value)
{
	return size_t(std::upper_bound(bases.begin(), bases.end(), value) - bases.begin()) - 1;
}

void PutMatch(BitWriter& writer, size_t length, size_t distance)
{
	const size_t lengthAt = LastNotAbove(LengthBase, length);
	PutFixedLiteral(writer, uint32_t(257 + lengthAt));
	writer.Put(uint32_t(length - LengthBase[lengthAt]), LengthBits[lengthAt]);
	const size_t distanceAt = LastNotAbove(DistanceBase, distance);
	writer.PutCode(uint32_t(distanceAt), 5);
	writer.Put(uint32_t(distance - DistanceBase[distanceAt]), DistanceBits[distanceAt]);
}

} // namespace

uint32_t Crc32(std::span<const std::byte> bytes, uint32_t before)
{
	static const std::array<uint32_t, 256> s_Table = []
	{
		std::array<uint32_t, 256> table{};
		for (uint32_t i = 0; i < 256; ++i)
		{
			uint32_t value = i;
			for (int bit = 0; bit < 8; ++bit)
				value = (value >> 1) ^ ((value & 1) ? 0xedb88320u : 0u);
			table[i] = value;
		}
		return table;
	}();
	uint32_t crc = ~before;
	for (const std::byte byte : bytes)
		crc = s_Table[(crc ^ uint32_t(byte)) & 0xff] ^ (crc >> 8);
	return ~crc;
}

uint32_t Adler32(std::span<const std::byte> bytes)
{
	uint32_t a = 1, b = 0;
	for (const std::byte byte : bytes)
	{
		a = (a + uint32_t(byte)) % 65521;
		b = (b + a) % 65521;
	}
	return (b << 16) | a;
}

Result<std::vector<std::byte>> ZlibDecompress(std::span<const std::byte> bytes, size_t mostBytes)
{
	const Error damaged{"the compressed data is damaged"};
	if (bytes.size() < 6)
		return Error{"the compressed data is cut short"};
	const uint32_t first = uint32_t(bytes[0]), second = uint32_t(bytes[1]);
	if ((first & 0x0f) != 8 || (first * 256 + second) % 31 != 0 || (second & 0x20))
		return Error{"this is not zlib data"};

	BitReader reader(bytes.subspan(2, bytes.size() - 6));
	std::vector<std::byte> out;
	for (bool last = false; !last;)
	{
		last = reader.Take(1) != 0;
		const uint32_t kind = reader.Take(2);
		if (kind == 3)
			return damaged;
		if (kind == 0)
		{
			reader.ToByte();
			const uint32_t length = reader.Take(16), check = reader.Take(16);
			if ((length ^ 0xffff) != check || out.size() + length > mostBytes)
				return damaged;
			for (uint32_t i = 0; i < length && !reader.PastEnd(); ++i)
				out.push_back(std::byte(reader.Take(8)));
		}
		else
		{
			HuffmanCode literals, distances;
			if (kind == 1)
				FixedCodes(literals, distances);
			else if (!ReadCodes(reader, literals, distances))
				return damaged;
			while (true)
			{
				const int symbol = literals.Read(reader);
				if (symbol < 0 || symbol > 285 || reader.PastEnd())
					return damaged;
				if (symbol == 256)
					break;
				if (symbol < 256)
				{
					if (out.size() >= mostBytes)
						return Error{"the compressed data is larger than expected"};
					out.push_back(std::byte(symbol));
					continue;
				}
				const size_t lengthAt = size_t(symbol - 257);
				const size_t length = LengthBase[lengthAt] + reader.Take(LengthBits[lengthAt]);
				const int distanceSymbol = distances.Read(reader);
				if (distanceSymbol < 0 || distanceSymbol > 29)
					return damaged;
				const size_t distance =
					DistanceBase[size_t(distanceSymbol)] + reader.Take(DistanceBits[size_t(distanceSymbol)]);
				if (distance > out.size())
					return damaged;
				if (out.size() + length > mostBytes)
					return Error{"the compressed data is larger than expected"};
				for (size_t i = 0; i < length; ++i)
					out.push_back(out[out.size() - distance]);
			}
		}
		if (reader.PastEnd())
			return Error{"the compressed data is cut short"};
	}

	uint32_t expected = 0;
	for (const std::byte byte : bytes.last(4))
		expected = (expected << 8) | uint32_t(byte);
	if (expected != Adler32(out))
		return damaged;
	return out;
}

std::vector<std::byte> ZlibCompress(std::span<const std::byte> bytes)
{
	BitWriter writer;
	writer.Bytes = {std::byte{0x78}, std::byte{0x01}};
	writer.Put(1, 1); // The last block: there is only this one.
	writer.Put(1, 2); // With the fixed codes.

	// Earlier places by a hash of the three bytes there: the newest of each, and from each place to the one before it.
	constexpr size_t HashSize = 1 << 15;
	constexpr int MostTries = 32;
	std::vector<int64_t> newest(HashSize, -1), older(WindowSize, -1);
	const auto hashAt = [&](size_t at)
	{
		const uint32_t three = uint32_t(bytes[at]) | uint32_t(bytes[at + 1]) << 8 | uint32_t(bytes[at + 2]) << 16;
		return size_t((three * 2654435761u) >> 17);
	};
	const auto remember = [&](size_t at)
	{
		if (at + ShortestMatch > bytes.size())
			return;
		int64_t& slot = newest[hashAt(at)];
		older[at % WindowSize] = slot;
		slot = int64_t(at);
	};

	for (size_t at = 0; at < bytes.size();)
	{
		size_t bestLength = 0, bestDistance = 0;
		if (at + ShortestMatch <= bytes.size())
		{
			const size_t most = std::min(LongestMatch, bytes.size() - at);
			int64_t candidate = newest[hashAt(at)];
			for (int tries = 0; tries < MostTries && candidate >= 0 && at - size_t(candidate) < WindowSize; ++tries)
			{
				size_t length = 0;
				while (length < most && bytes[size_t(candidate) + length] == bytes[at + length])
					++length;
				if (length > bestLength)
				{
					bestLength = length;
					bestDistance = at - size_t(candidate);
					if (length == most)
						break;
				}
				candidate = older[size_t(candidate) % WindowSize];
			}
		}
		const size_t step = bestLength >= ShortestMatch ? bestLength : 1;
		if (step > 1)
			PutMatch(writer, bestLength, bestDistance);
		else
			PutFixedLiteral(writer, uint32_t(bytes[at]));
		for (size_t i = 0; i < step; ++i)
			remember(at + i);
		at += step;
	}
	PutFixedLiteral(writer, 256);
	writer.Finish();
	const uint32_t check = Adler32(bytes);
	for (int shift = 24; shift >= 0; shift -= 8)
		writer.Bytes.push_back(std::byte(check >> shift & 0xff));
	return std::move(writer.Bytes);
}

} // namespace Engine
