#include "Engine/Core/Image.h"

#include "Engine/Core/Deflate.h"
#include "Engine/Core/File.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace Engine
{
namespace
{

constexpr std::array<uint8_t, 8> Signature = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
constexpr uint32_t MostSide = 16384;

void PutBig(std::vector<std::byte>& out, uint32_t value)
{
	for (int shift = 24; shift >= 0; shift -= 8)
		out.push_back(std::byte(value >> shift & 0xff));
}

uint32_t GetBig(std::span<const std::byte> bytes)
{
	return uint32_t(bytes[0]) << 24 | uint32_t(bytes[1]) << 16 | uint32_t(bytes[2]) << 8 | uint32_t(bytes[3]);
}

void PutChunk(std::vector<std::byte>& out, const char* kind, std::span<const std::byte> data)
{
	PutBig(out, uint32_t(data.size()));
	const size_t begin = out.size();
	for (int i = 0; i < 4; ++i)
		out.push_back(std::byte(kind[i]));
	out.insert(out.end(), data.begin(), data.end());
	PutBig(out, Crc32(std::span(out).subspan(begin)));
}

int Paeth(int left, int up, int corner)
{
	const int guess = left + up - corner;
	const int toLeft = std::abs(guess - left), toUp = std::abs(guess - up), toCorner = std::abs(guess - corner);
	if (toLeft <= toUp && toLeft <= toCorner)
		return left;
	return toUp <= toCorner ? up : corner;
}

// Each row says in its first byte how it was made from its neighbours; this takes that back.
bool Unfilter(std::vector<std::byte>& rows, size_t rowBytes, size_t height, size_t pixelBytes)
{
	const std::vector<std::byte> nothing(rowBytes);
	const std::byte* above = nothing.data();
	for (size_t y = 0; y < height; ++y)
	{
		std::byte* row = &rows[y * (rowBytes + 1)];
		const int filter = int(*row++);
		if (filter > 4)
			return false;
		for (size_t x = 0; x < rowBytes; ++x)
		{
			const int left = x >= pixelBytes ? int(row[x - pixelBytes]) : 0;
			const int up = int(above[x]);
			const int corner = x >= pixelBytes ? int(above[x - pixelBytes]) : 0;
			const int add = filter == 1   ? left
							: filter == 2 ? up
							: filter == 3 ? (left + up) / 2
							: filter == 4 ? Paeth(left, up, corner)
										  : 0;
			row[x] = std::byte((int(row[x]) + add) & 0xff);
		}
		above = row;
	}
	return true;
}

bool IsPng(std::span<const std::byte> bytes)
{
	return bytes.size() >= Signature.size() && std::memcmp(bytes.data(), Signature.data(), Signature.size()) == 0;
}

Result<Image> Load(const std::filesystem::path& path, Result<Image> (*decode)(std::span<const std::byte>))
{
	Result<std::vector<std::byte>> bytes = ReadFile(path);
	if (!bytes)
		return bytes.GetError();
	Result<Image> image = decode(*bytes);
	if (!image)
		return Error{image.GetError().Message, PathToUtf8(path)};
	return image;
}

} // namespace

std::vector<std::byte> EncodePng(const Image& image)
{
	std::vector<std::byte> rows;
	rows.reserve((size_t(image.Width) * 4 + 1) * image.Height);
	for (uint32_t y = 0; y < image.Height; ++y)
	{
		rows.push_back(std::byte{2}); // Each row as its difference to the one above: renders compress well so.
		for (size_t x = 0; x < size_t(image.Width) * 4; ++x)
		{
			const uint8_t above = y > 0 ? image.At(0, y - 1)[x] : uint8_t(0);
			rows.push_back(std::byte(uint8_t(image.At(0, y)[x] - above)));
		}
	}

	std::vector<std::byte> out;
	for (const uint8_t byte : Signature)
		out.push_back(std::byte(byte));
	std::vector<std::byte> header;
	PutBig(header, image.Width);
	PutBig(header, image.Height);
	for (const int value : {8, 6, 0, 0, 0}) // Eight bits, colour with alpha, and the only methods there are.
		header.push_back(std::byte(value));
	PutChunk(out, "IHDR", header);
	PutChunk(out, "IDAT", ZlibCompress(rows));
	PutChunk(out, "IEND", {});
	return out;
}

Result<Image> DecodePng(std::span<const std::byte> bytes)
{
	if (!IsPng(bytes))
		return Error{"this is not a PNG picture"};

	uint32_t width = 0, height = 0, depth = 0, kind = 0;
	std::vector<std::byte> packed;
	std::span<const std::byte> palette, transparency;
	bool ended = false;
	for (size_t at = 8; !ended;)
	{
		if (bytes.size() - at < 12)
			return Error{"the picture is cut short"};
		const size_t length = GetBig(bytes.subspan(at));
		if (length > bytes.size() - at - 12)
			return Error{"the picture is cut short"};
		const std::string_view name(reinterpret_cast<const char*>(&bytes[at + 4]), 4);
		const std::span<const std::byte> data = bytes.subspan(at + 8, length);
		if (GetBig(bytes.subspan(at + 8 + length)) != Crc32(bytes.subspan(at + 4, length + 4)))
			return Error{"the picture is damaged"};
		if (name == "IHDR")
		{
			if (length != 13)
				return Error{"the picture is damaged"};
			width = GetBig(data);
			height = GetBig(data.subspan(4));
			depth = uint32_t(data[8]);
			kind = uint32_t(data[9]);
			if (data[12] != std::byte{0})
				return Error{"interlaced PNG pictures are not supported: save it without interlacing"};
		}
		else if (name == "PLTE")
			palette = data;
		else if (name == "tRNS")
			transparency = data;
		else if (name == "IDAT")
			packed.insert(packed.end(), data.begin(), data.end());
		else if (name == "IEND")
			ended = true;
		else if (!(uint8_t(name[0]) & 0x20))
			return Error{"the picture needs a PNG feature that is not known: " + std::string(name)};
		at += length + 12;
	}
	if (width == 0 || height == 0 || width > MostSide || height > MostSide)
		return Error{"the picture's size is not supported: at most 16384 pixels a side"};

	const uint32_t channels = kind == 0 || kind == 3 ? 1 : kind == 2 ? 3 : kind == 4 ? 2 : kind == 6 ? 4 : 0;
	const bool depthFits = depth == 8 || (depth == 16 && kind != 3) ||
						   ((depth == 1 || depth == 2 || depth == 4) && (kind == 0 || kind == 3));
	if (channels == 0 || !depthFits || (kind == 3 && (palette.empty() || palette.size() % 3 != 0)))
		return Error{"the picture is damaged"};

	const size_t rowBytes = (size_t(width) * channels * depth + 7) / 8;
	Result<std::vector<std::byte>> rows = ZlibDecompress(packed, (rowBytes + 1) * height);
	if (!rows)
		return rows.GetError();
	if (rows->size() != (rowBytes + 1) * height ||
		!Unfilter(*rows, rowBytes, height, std::max<size_t>(1, size_t(channels) * depth / 8)))
		return Error{"the picture is damaged"};

	Image image(width, height);
	const uint32_t most = (1u << std::min(depth, 8u)) - 1;
	for (uint32_t y = 0; y < height; ++y)
	{
		const std::byte* row = &(*rows)[y * (rowBytes + 1) + 1];
		for (uint32_t x = 0; x < width; ++x)
		{
			std::array<uint32_t, 4> sample{}; // As stored, the upper eight bits of sixteen.
			std::array<uint32_t, 4> whole{};
			for (uint32_t c = 0; c < channels; ++c)
			{
				const size_t bit = (size_t(x) * channels + c) * depth;
				if (depth == 16)
				{
					sample[c] = uint32_t(row[bit / 8]);
					whole[c] = sample[c] << 8 | uint32_t(row[bit / 8 + 1]);
				}
				else
					whole[c] = sample[c] = uint32_t(row[bit / 8]) >> (8 - depth - bit % 8) & most;
			}
			uint8_t* pixel = image.At(x, y);
			pixel[3] = 255;
			if (kind == 3)
			{
				if ((sample[0] + 1) * 3 > palette.size())
					return Error{"the picture is damaged"};
				for (uint32_t c = 0; c < 3; ++c)
					pixel[c] = uint8_t(palette[sample[0] * 3 + c]);
				if (sample[0] < transparency.size())
					pixel[3] = uint8_t(transparency[sample[0]]);
				continue;
			}
			const bool grey = channels < 3;
			for (uint32_t c = 0; c < 3; ++c)
				pixel[c] = uint8_t(sample[grey ? 0 : c] * 255 / most);
			if (channels == 2 || channels == 4)
				pixel[3] = uint8_t(sample[channels - 1]);
			else if (transparency.size() >= size_t(channels) * 2) // One colour stands for "nothing here".
			{
				bool same = true;
				for (uint32_t c = 0; c < channels; ++c)
					same = same && whole[c] == (uint32_t(transparency[c * 2]) << 8 | uint32_t(transparency[c * 2 + 1]));
				pixel[3] = same ? 0 : 255;
			}
		}
	}
	return image;
}

Result<void> SavePng(const std::filesystem::path& path, const Image& image)
{
	return WriteFile(path, EncodePng(image));
}

Result<Image> DecodeImage(std::span<const std::byte> bytes)
{
	if (IsJpeg(bytes))
		return DecodeJpeg(bytes);
	if (IsPng(bytes))
		return DecodePng(bytes);
	return Error{"this is neither a PNG nor a JPEG picture"};
}

Result<Image> LoadPng(const std::filesystem::path& path)
{
	return Load(path, DecodePng);
}

Result<Image> LoadPicture(const std::filesystem::path& path)
{
	return Load(path, DecodeImage);
}

namespace
{

// What each pixel of a row, or of a column, is mixed from.
struct Mixture
{
	size_t Count = 0; // For each of them.
	std::vector<uint32_t> From;
	std::vector<float> Weights;
};

// `begin`: where the first one begins among the old ones, `step`: how many of those it covers.
Mixture MixtureOf(uint32_t before, uint32_t after, double begin, double step)
{
	// Catmull-Rom's curve, which keeps edges sharp. When a picture gets smaller it is as much wider as each pixel
	// covers.
	const auto curve = [](double x)
	{
		x = std::abs(x);
		return x < 1 ? (1.5 * x - 2.5) * x * x + 1 : x < 2 ? ((-0.5 * x + 2.5) * x - 4) * x + 2 : 0;
	};
	const double width = std::max(1.0, step);
	Mixture mixture{.Count = static_cast<size_t>(std::ceil(4 * width)) + 1, .From = {}, .Weights = {}};
	mixture.From.reserve(after * mixture.Count);
	mixture.Weights.reserve(after * mixture.Count);
	for (uint32_t i = 0; i < after; i++)
	{
		const double middle = begin + (i + 0.5) * step - 0.5;
		const auto first = static_cast<int64_t>(std::floor(middle - 2 * width)) + 1;
		const size_t start = mixture.Weights.size();
		double sum = 0;
		for (size_t k = 0; k < mixture.Count; k++)
		{
			const int64_t at = first + static_cast<int64_t>(k);
			const double weight = curve((static_cast<double>(at) - middle) / width);
			mixture.From.push_back(static_cast<uint32_t>(std::clamp<int64_t>(at, 0, int64_t(before) - 1)));
			mixture.Weights.push_back(static_cast<float>(weight));
			sum += weight;
		}
		for (size_t k = start; k < mixture.Weights.size(); k++)
			mixture.Weights[k] /= static_cast<float>(sum);
	}
	return mixture;
}

} // namespace

Image Scaled(const Image& image, uint32_t width, uint32_t height, float left, float top)
{
	Image scaled(width, height);
	if (image.Pixels.empty() || scaled.Pixels.empty() || (image.Width == width && image.Height == height))
		return image.Width == width && image.Height == height ? image : scaled;
	const double step = std::min(double(image.Width) / width, double(image.Height) / height);
	const Mixture across = MixtureOf(image.Width, width, (image.Width - width * step) * left, step),
				  down = MixtureOf(image.Height, height, (image.Height - height * step) * top, step);

	// Colours are mixed by how much of them is seen: what is clear has none.
	std::vector<float> rows(size_t(width) * image.Height * 4);
	std::vector<float> row(size_t(image.Width) * 4);
	for (uint32_t y = 0; y < image.Height; y++)
	{
		const uint8_t* from = image.At(0, y);
		for (size_t x = 0; x < row.size(); x += 4)
		{
			const float alpha = float(from[x + 3]) / 255;
			row[x] = float(from[x]) * alpha;
			row[x + 1] = float(from[x + 1]) * alpha;
			row[x + 2] = float(from[x + 2]) * alpha;
			row[x + 3] = float(from[x + 3]);
		}
		float* to = &rows[size_t(y) * width * 4];
		for (size_t x = 0, k = 0; x < width; x++, to += 4)
			for (size_t end = k + across.Count; k < end; k++)
			{
				const float* pixel = &row[size_t(across.From[k]) * 4];
				const float weight = across.Weights[k];
				for (size_t c = 0; c < 4; c++)
					to[c] += pixel[c] * weight;
			}
	}
	row.resize(size_t(width) * 4);
	for (uint32_t y = 0; y < height; y++)
	{
		std::fill(row.begin(), row.end(), 0.0f);
		for (size_t k = y * down.Count; k < (y + 1) * down.Count; k++)
		{
			const float* from = &rows[size_t(down.From[k]) * width * 4];
			const float weight = down.Weights[k];
			for (size_t x = 0; x < row.size(); x++)
				row[x] += from[x] * weight;
		}
		uint8_t* to = scaled.At(0, y);
		for (size_t x = 0; x < row.size(); x += 4)
		{
			const float alpha = std::clamp(row[x + 3], 0.0f, 255.0f), back = alpha > 0.5f ? 255 / alpha : 0;
			for (size_t c = 0; c < 3; c++)
				to[x + c] = static_cast<uint8_t>(std::clamp(row[x + c] * back + 0.5f, 0.0f, 255.0f));
			to[x + 3] = static_cast<uint8_t>(alpha + 0.5f);
		}
	}
	return scaled;
}

ImageDifference Compare(const Image& a, const Image& b, int tolerance)
{
	if (a.Width != b.Width || a.Height != b.Height || a.Pixels.empty())
		return {1, 255, 255};
	ImageDifference difference;
	size_t off = 0, sum = 0;
	for (size_t pixel = 0; pixel < a.Pixels.size(); pixel += 4)
	{
		int greatest = 0;
		for (size_t c = 0; c < 4; ++c)
		{
			const int apart = std::abs(int(a.Pixels[pixel + c]) - int(b.Pixels[pixel + c]));
			greatest = std::max(greatest, apart);
			sum += size_t(apart);
		}
		off += greatest > tolerance ? 1 : 0;
		difference.Greatest = std::max(difference.Greatest, greatest);
	}
	difference.Share = double(off) / double(a.Pixels.size() / 4);
	difference.Average = double(sum) / double(a.Pixels.size());
	return difference;
}

} // namespace Engine
