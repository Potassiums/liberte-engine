#include "Engine/Core/Deflate.h"
#include "Engine/Core/HdrImage.h"
#include "Engine/Core/Image.h"
#include "Unit/JpegSamples.h"
#include "Unit/PngSamples.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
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

TEST_CASE("JPEG pictures of each kind are read")
{
	for (const Tests::JpegSample& sample : Tests::JpegSamples)
	{
		INFO("sample: ", std::string(sample.Name));
		const auto image = DecodeImage(FromHex(sample.Hex));
		REQUIRE_MESSAGE(image.IsOk(), image.GetError().Describe());
		REQUIRE_EQ(image->Width, Tests::JpegSide);
		REQUIRE_EQ(image->Height, Tests::JpegSide);
		const uint32_t last = Tests::JpegSide - 1;
		const uint8_t* corners[] = {image->At(0, 0), image->At(last, 0), image->At(0, last), image->At(last, last)};
		for (int corner = 0; corner < 4; ++corner)
		{
			INFO("corner ", corner);
			for (int c = 0; c < 3; ++c)
				CHECK_LE(std::abs(corners[corner][c] - sample.Colours[corner][c]), 6);
			CHECK_EQ(corners[corner][3], 255);
		}
	}
}

TEST_CASE("Damaged JPEG pictures do no harm")
{
	// They may be read wrongly, as JPEG has no checksum. AddressSanitizer sees whether anything out of bounds is
	// touched.
	for (const Tests::JpegSample& sample : Tests::JpegSamples)
	{
		const std::vector<std::byte> bytes = FromHex(sample.Hex);
		for (size_t length = 0; length < bytes.size(); length += 7)
			(void)DecodeJpeg(std::vector<std::byte>(bytes.begin(), bytes.begin() + ptrdiff_t(length)));
		uint32_t seed = 1;
		const auto random = [&seed] { return (seed = seed * 1664525 + 1013904223) >> 12; };
		for (int i = 0; i < 300; ++i)
		{
			std::vector<std::byte> damaged = bytes;
			for (int j = 0; j < 3; ++j)
				damaged[3 + random() % (damaged.size() - 3)] = std::byte(random() & 0xff);
			const auto image = DecodeJpeg(damaged);
			if (image)
				CHECK_LE(image->Width, 16384);
			else
				CHECK_FALSE(image.GetError().Message.empty());
		}
	}
}

TEST_CASE("A picture's kind is told by its content")
{
	CHECK(DecodeImage(EncodePng(Image(2, 3))).IsOk());
	const auto neither = DecodeImage(Bytes("GIF89a, or anything else"));
	REQUIRE_FALSE(neither.IsOk());
	CHECK_EQ(neither.GetError().Message, "this is neither a PNG nor a JPEG picture");
	CHECK_FALSE(DecodeImage({}).IsOk());
	CHECK_FALSE(DecodeJpeg(EncodePng(Image(2, 3))).IsOk());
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

TEST_CASE("A picture in another size keeps its colours")
{
	const auto fill = [](uint32_t width, uint32_t height, auto colorAt)
	{
		Image image(width, height);
		for (uint32_t y = 0; y < height; y++)
			for (uint32_t x = 0; x < width; x++)
			{
				const std::array<uint8_t, 4> color = colorAt(x, y);
				std::copy(color.begin(), color.end(), image.At(x, y));
			}
		return image;
	};
	using Color = std::array<uint8_t, 4>;
	const auto at = [](const Image& image, uint32_t x, uint32_t y)
	{
		const uint8_t* pixel = image.At(x, y);
		return Color{pixel[0], pixel[1], pixel[2], pixel[3]};
	};
	constexpr Color Red{255, 0, 0, 255}, Blue{0, 0, 255, 255}, Clear{0, 255, 0, 0};

	SUBCASE("of one colour")
	{
		const Color color{12, 130, 251, 255};
		const Image plain = fill(100, 60, [&](uint32_t, uint32_t) { return color; });
		for (const auto& [width, height] : {std::pair(37u, 91u), std::pair(1u, 1u), std::pair(260u, 11u)})
		{
			const Image other = Scaled(plain, width, height);
			REQUIRE_EQ(other.Width, width);
			REQUIRE_EQ(other.Height, height);
			CHECK(Compare(other, fill(width, height, [&](uint32_t, uint32_t) { return color; }), 1).Share == 0);
		}
		CHECK(Scaled(plain, 100, 60).Pixels == plain.Pixels);
		CHECK_EQ(at(Scaled(Image(), 3, 3), 1, 1)[3], Image(3, 3).At(1, 1)[3]);
	}
	SUBCASE("cut at the sides")
	{
		const Image halves = fill(200, 100, [&](uint32_t x, uint32_t) { return x < 100 ? Red : Blue; });
		const Image left = Scaled(halves, 100, 100, 0), middle = Scaled(halves, 100, 100),
					right = Scaled(halves, 50, 50, 1);
		CHECK_EQ(at(left, 98, 50), Red);
		CHECK_EQ(at(middle, 48, 50), Red);
		CHECK_EQ(at(middle, 51, 50), Blue);
		CHECK_EQ(at(right, 2, 25), Blue);
	}
	SUBCASE("cut above and below")
	{
		const Image halves = fill(100, 200, [&](uint32_t, uint32_t y) { return y < 100 ? Red : Blue; });
		CHECK_EQ(at(Scaled(halves, 100, 100, 0.5f, 0), 50, 98), Red);
		CHECK_EQ(at(Scaled(halves, 100, 100, 0.5f, 1), 50, 1), Blue);
	}
	SUBCASE("without the colour of what is clear")
	{
		const Image edge = fill(64, 64, [&](uint32_t x, uint32_t) { return x < 31 ? Red : Clear; });
		for (const uint32_t side : {20u, 150u})
		{
			const Image other = Scaled(edge, side, side);
			for (uint32_t x = 0; x < side; x++)
				if (at(other, x, side / 2)[3] > 8)
				{
					CHECK_LE(at(other, x, side / 2)[1], 2);
					CHECK_GE(at(other, x, side / 2)[0], 253);
				}
		}
	}
	SUBCASE("with all that was between the pixels that are left")
	{
		const Image board = fill(64, 64,
			[](uint32_t x, uint32_t y)
			{
				const uint8_t light = (x + y) % 2 ? 255 : 0;
				return Color{light, light, light, 255};
			});
		const Image small = Scaled(board, 16, 16);
		for (uint32_t x = 2; x < 14; x++)
			CHECK_LE(std::abs(int(at(small, x, 8)[0]) - 128), 3);
	}
}

TEST_CASE("Pictures of light are read as they were written")
{
	HdrImage image(9, 3);
	for (size_t i = 0; i < image.Pixels.size(); i++)
		image.Pixels[i] = std::ldexp(static_cast<float>(128 + i), static_cast<int>(i / 3) - 10);
	const std::vector<std::byte> bytes = EncodeHdr(image);
	const Result<HdrImage> back = DecodeHdr(bytes);
	REQUIRE_MESSAGE(back.IsOk(), back.GetError().Message);
	CHECK_EQ(back->Width, 9);
	CHECK_EQ(back->Height, 3);
	CHECK_EQ(back->Pixels, image.Pixels);

	// Any part of it is an error and no crash.
	for (size_t length = 0; length < bytes.size(); length++)
		CHECK_FALSE(DecodeHdr(std::span(bytes).first(length)).IsOk());
}

TEST_CASE("Packed pictures of light are read")
{
	const auto read = [](std::string_view head, std::string_view rows)
	{
		std::vector<std::byte> bytes = Bytes(head);
		for (const std::byte byte : Bytes(rows))
			bytes.push_back(byte);
		return DecodeHdr(bytes);
	};
	using namespace std::string_view_literals;
	// Two rows of eight: a run and single numbers, each channel by itself.
	const std::string_view row = "\x02\x02\x00\x08"
								 "\x88\x80"
								 "\x08\x01\x02\x03\x04\x05\x06\x07\x08"
								 "\x84\x10\x04\x20\x21\x22\x23"
								 "\x88\x81"sv;
	const std::string head = "#?RADIANCE\n# made by hand\nFORMAT=32-bit_rle_rgbe\nEXPOSURE=2\n\n-Y 2 +X 8\n";
	const Result<HdrImage> packed = read(head, std::string(row) + std::string(row));
	REQUIRE_MESSAGE(packed.IsOk(), packed.GetError().Message);
	CHECK_EQ(packed->At(0, 0)[0], 0.5f); // 128 / 256 * 2 / 2
	CHECK_EQ(packed->At(7, 1)[1], 8.0f / 256);
	CHECK_EQ(packed->At(3, 1)[2], 16.0f / 256);
	CHECK_EQ(packed->At(4, 1)[2], 32.0f / 256);
	// The older way: three ones and a count.
	const Result<HdrImage> old = read("#?RGBE\n\n-Y 1 +X 4\n", "\x80\x40\x20\x81\x01\x01\x01\x03"sv);
	REQUIRE_MESSAGE(old.IsOk(), old.GetError().Message);
	CHECK_EQ(old->At(3, 0)[1], 0.5f);

	const auto failure = [&](std::string_view first, std::string_view rows)
	{ return read(first, rows).GetError().Message; };
	CHECK_EQ(failure("GIF89a", ""), "this is not a Radiance picture (.hdr)");
	CHECK_EQ(failure("#?RADIANCE\nFORMAT=32-bit_rle_xyze\n\n", ""),
		"the picture has the format 32-bit_rle_xyze; only 32-bit_rle_rgbe is supported");
	CHECK_EQ(failure("#?RADIANCE\n\n+X 8 -Y 2\n", "").substr(0, 54),
		"the picture's size is damaged or not supported: it has");
	CHECK_EQ(failure("#?RADIANCE\n\n-Y 1 +X 4\n", "\x01\x01\x01\x04"sv),
		"the picture is damaged or cut short, in row 1 of 1");
}

TEST_SUITE_END();
