#include "Engine/Interface/GlyphPicture.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Engine
{

namespace
{

constexpr float MostPixels = 4096; // To each side. Nobody sees a letter that large.

struct Line
{
	vec2 From, To;
};

// So many lines that nobody sees that they are straight.
void AddLines(const GlyphCurve& curve, float size, vec2 shift, std::vector<Line>& lines)
{
	const vec2 from = curve.From * size + shift, middle = curve.Middle * size + shift, to = curve.To * size + shift;
	if (curve.IsLine)
	{
		lines.push_back({from, to});
		return;
	}
	const float bend = glm::length(from - middle * 2.0f + to);
	const int count = std::clamp(static_cast<int>(std::ceil(std::sqrt(bend * 2.5f))), 1, 64);
	vec2 last = from;
	for (int i = 1; i <= count; i++)
	{
		const float t = float(i) / float(count), back = 1 - t;
		const vec2 here = i == count ? to : from * (back * back) + middle * (2 * back * t) + to * (t * t);
		lines.push_back({last, here});
		last = here;
	}
}

// Every line changes in each row how much of the pixels to its right is inside. Added up from the left, that is how
// much of each pixel is.
void AddEdge(const Line& line, uvec2 size, std::vector<float>& changes)
{
	if (line.From.y == line.To.y)
		return;
	const float direction = line.From.y < line.To.y ? 1.0f : -1.0f;
	const vec2 top = direction > 0 ? line.From : line.To, bottom = direction > 0 ? line.To : line.From;
	const float slope = (bottom.x - top.x) / (bottom.y - top.y);
	const size_t across = size.x + 2;
	const auto first = static_cast<uint32_t>(std::max(0.0f, std::floor(top.y)));
	for (uint32_t row = first; row < size.y && float(row) < bottom.y; row++)
	{
		const float from = std::max(top.y, float(row)), to = std::min(bottom.y, float(row + 1));
		const float share = (to - from) * direction;
		if (to <= from)
			continue;
		float left = top.x + (from - top.y) * slope, right = top.x + (to - top.y) * slope;
		if (left > right)
			std::swap(left, right);
		left = std::clamp(left, 0.0f, float(size.x));
		right = std::clamp(right, 0.0f, float(size.x));
		float* pixels = changes.data() + row * across;
		const auto begin = static_cast<size_t>(left), end = static_cast<size_t>(std::ceil(right));
		if (end <= begin + 1) // In one pixel.
		{
			const float inside = 1 - ((left + right) / 2 - float(begin)); // To the right of it.
			pixels[begin] += share * inside;
			pixels[begin + 1] += share * (1 - inside);
			continue;
		}
		const float each = 1 / (right - left);
		float before = 0; // How much of the pixels so far was to the right of the line.
		for (size_t x = begin; x < end; x++)
		{
			const float low = std::max(left, float(x)), high = std::min(right, float(x + 1));
			// The part of the line in this pixel, and what of it is to its right.
			const float crossed = (high - low) * each, passed = (low - left) * each;
			const float area = passed + crossed * (float(x + 1) - (low + high) / 2);
			pixels[x] += share * (area - before);
			before = area;
		}
		pixels[end] += share * (1 - before);
	}
}

void AddNearness(const Line& line, float reach, uvec2 size, std::vector<float>& distances)
{
	const vec2 low = glm::min(line.From, line.To) - reach, high = glm::max(line.From, line.To) + reach;
	const vec2 along = line.To - line.From;
	const float square = glm::dot(along, along);
	const auto from = [](float value) { return static_cast<uint32_t>(std::max(0.0f, std::floor(value))); };
	for (uint32_t y = from(low.y); y < size.y && float(y) < high.y; y++)
		for (uint32_t x = from(low.x); x < size.x && float(x) < high.x; x++)
		{
			const vec2 at = vec2(x, y) + 0.5f - line.From;
			const float share = square > 0 ? std::clamp(glm::dot(at, along) / square, 0.0f, 1.0f) : 0.0f;
			const vec2 away = at - along * share;
			float& nearest = distances[size_t(y) * size.x + x];
			nearest = std::min(nearest, glm::dot(away, away));
		}
}

} // namespace

GlyphPicture DrawGlyph(std::span<const GlyphCurve> curves, float size, vec2 shift, float outline)
{
	GlyphPicture picture;
	if (curves.empty() || !(size > 0))
		return picture;
	std::vector<Line> lines;
	lines.reserve(curves.size() * 4);
	for (const GlyphCurve& curve : curves)
		AddLines(curve, size, shift, lines);
	vec2 low(std::numeric_limits<float>::max()), high(-std::numeric_limits<float>::max());
	for (const Line& line : lines)
	{
		low = glm::min(low, glm::min(line.From, line.To));
		high = glm::max(high, glm::max(line.From, line.To));
	}
	const float reach = outline > 0 ? outline + 1 : 0;
	low = glm::floor(glm::max(low - reach, vec2(-MostPixels)));
	high = glm::ceil(glm::min(high + reach, vec2(MostPixels)));
	if (!(high.x > low.x && high.y > low.y))
		return picture;
	picture.Corner = ivec2(low);
	picture.Size = uvec2(high - low);
	for (Line& line : lines)
		line = {line.From - low, line.To - low};

	std::vector<float> changes(size_t(picture.Size.x + 2) * picture.Size.y);
	for (const Line& line : lines)
		AddEdge(line, picture.Size, changes);
	std::vector<float> distances;
	if (outline > 0)
	{
		distances.assign(size_t(picture.Size.x) * picture.Size.y, std::numeric_limits<float>::max());
		for (const Line& line : lines)
			AddNearness(line, reach, picture.Size, distances);
	}
	picture.Pixels.resize(size_t(picture.Size.x) * picture.Size.y);
	for (uint32_t y = 0; y < picture.Size.y; y++)
	{
		float sum = 0;
		for (uint32_t x = 0; x < picture.Size.x; x++)
		{
			const size_t at = size_t(y) * picture.Size.x + x;
			sum += changes[size_t(y) * (picture.Size.x + 2) + x];
			float inside = std::min(std::abs(sum), 1.0f);
			if (outline > 0)
				inside = std::max(inside, std::clamp(outline + 0.5f - std::sqrt(distances[at]), 0.0f, 1.0f));
			picture.Pixels[at] = static_cast<uint8_t>(std::lround(inside * 255));
		}
	}
	return picture;
}

} // namespace Engine
