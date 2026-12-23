#include "Engine/Core/Deflate.h"
#include "Engine/Core/Image.h"
#include "Unit/PngSamples.h"

#include <doctest/doctest.h>

#include <cstring>
#include <string_view>

using namespace Engine;

namespace
{

std::vector<std::byte> Bytes(std::string_view text)
{
	const auto* data = reinterpret_cast<const std::byte*>(text.data());
	return {data, data + text.size()};
}

std::vector<std::byte> FromHex(std::string_view hex)
{
	std::vector<std::byte> bytes;
	const auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
	for (size_t i = 0; i + 1 < hex.size(); i += 2)
		bytes.push_back(std::byte(digit(hex[i]) * 16 + digit(hex[i + 1])));
	return bytes;
}

} // namespace

TEST_SUITE_BEGIN("Image");

TEST_CASE("Checksums agree with the published values")
{
	CHECK_EQ(Crc32(Bytes("123456789")), 0xcbf43926u);
	CHECK_EQ(Adler32(Bytes("Wikipedia")), 0x11e60398u);
}

TEST_CASE("What is compressed comes back the same")
{
	std::vector<std::byte> noise(100000), zeros(300000), pattern(70000);
	uint32_t seed = 1;
	for (std::byte& byte : noise)
		byte = std::byte((seed = seed * 1664525 + 1013904223) >> 24);
	for (size_t i = 0; i < pattern.size(); ++i)
		pattern[i] = std::byte(i % 251 * (i / 5000));
	for (const auto& bytes : {std::vector<std::byte>{}, Bytes("a"), Bytes("abcabcabcabcabcabc"), noise, zeros, pattern})
	{
		const std::vector<std::byte> packed = ZlibCompress(bytes);
		const auto back = ZlibDecompress(packed, bytes.size());
		REQUIRE_MESSAGE(back.IsOk(), back.GetError().Describe());
		CHECK(*back == bytes);
	}
	CHECK_LT(ZlibCompress(zeros).size(), 4000);
}

TEST_CASE("Data compressed by zlib itself, with codes of its own, is read")
{
	// Python: zlib.compress(b"the engine reads what zlib wrote, " * 4 + bytes(range(64)), 9)
	const auto packed = FromHex(Tests::ZlibSample);
	const auto back = ZlibDecompress(packed, 1000);
	REQUIRE_MESSAGE(back.IsOk(), back.GetError().Describe());
	std::vector<std::byte> expected;
	for (int i = 0; i < 4; ++i)
		for (const std::byte byte : Bytes("the engine reads what zlib wrote, "))
			expected.push_back(byte);
	for (int i = 0; i < 64; ++i)
		expected.push_back(std::byte(i));
	CHECK(*back == expected);
}

TEST_CASE("Damaged compressed data is refused, wherever the damage is")
{
	const std::vector<std::byte> original = Bytes("some text that is long enough, some text that is long enough");
	const std::vector<std::byte> packed = ZlibCompress(original);
	for (size_t at = 0; at < packed.size(); ++at)
	{
		std::vector<std::byte> damaged = packed;
		damaged[at] ^= std::byte{0x10};
		const auto back = ZlibDecompress(damaged, 1000);
		CHECK_FALSE((back.IsOk() && *back != original));
	}
	for (size_t length = 0; length < packed.size(); ++length)
		CHECK_FALSE(ZlibDecompress(std::span(packed).first(length), 1000).IsOk());
	CHECK_FALSE(ZlibDecompress(packed, original.size() - 1).IsOk());
}

TEST_CASE("A picture survives being written as PNG and read")
{
	Image image(37, 21);
	for (uint32_t y = 0; y < image.Height; ++y)
		for (uint32_t x = 0; x < image.Width; ++x)
		{
			uint8_t* pixel = image.At(x, y);
			pixel[0] = uint8_t(x * 7);
			pixel[1] = uint8_t(y * 11);
			pixel[2] = uint8_t(x * y);
			pixel[3] = uint8_t(255 - x);
		}
	const auto bytes = EncodePng(image);
	const auto back = DecodePng(bytes);
	REQUIRE_MESSAGE(back.IsOk(), back.GetError().Describe());
	CHECK_EQ(back->Width, 37);
	CHECK_EQ(back->Height, 21);
	CHECK(back->Pixels == image.Pixels);
	CHECK_EQ(Compare(image, *back, 0).Greatest, 0);

	auto damaged = bytes;
	damaged[60] ^= std::byte{1};
	CHECK_FALSE(DecodePng(damaged).IsOk());
	for (size_t length = 0; length < bytes.size(); length += 13)
		CHECK_FALSE(DecodePng(std::span(bytes).first(length)).IsOk());
}

TEST_CASE("PNG pictures of other kinds are read")
{
	for (const Tests::PngSample& sample : Tests::PngSamples)
	{
		INFO("sample: ", std::string(sample.Name));
		const auto image = DecodePng(FromHex(sample.Hex));
		REQUIRE_MESSAGE(image.IsOk(), image.GetError().Describe());
		REQUIRE_EQ(image->Width, 2);
		CHECK_EQ(std::memcmp(image->At(0, 0), sample.First, 4), 0);
		CHECK_EQ(std::memcmp(image->At(1, 1), sample.Last, 4), 0);
	}
}

TEST_CASE("Comparing pictures counts what is off by more than the tolerance")
{
	Image a(10, 10), b(10, 10);
	b.At(3, 3)[0] = 5;
	b.At(4, 4)[1] = 50;
	const ImageDifference difference = Compare(a, b, 10);
	CHECK_EQ(difference.Share, doctest::Approx(0.01));
	CHECK_EQ(difference.Greatest, 50);
	CHECK_EQ(Compare(a, Image(9, 10), 10).Share, 1);
}

TEST_SUITE_END();
