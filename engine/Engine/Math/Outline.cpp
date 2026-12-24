#include "Engine/Math/Outline.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine
{

static float Cross(vec2 a, vec2 b)
{
	return a.x * b.y - a.y * b.x;
}

float TwiceTheArea(std::span<const vec2> points)
{
	float area = 0;
	for (size_t i = 0; i < points.size(); i++)
		area += Cross(points[i] - points[0], points[(i + 1) % points.size()] - points[0]);
	return area;
}

Result<void> CheckOutline(std::span<const vec2> points)
{
	const size_t count = points.size();
	if (count < 3 || count > s_MostOutlinePoints)
		return Error{std::format("needs 3 to {} points and has {}", s_MostOutlinePoints, count)};
	const float area = TwiceTheArea(points);
	if (std::abs(area) < 1e-8f)
		return Error{"has no area: its points lie on one line"};
	// Without a dent it turns the same way at every corner, and only once around in all.
	const float way = area > 0 ? 1.0f : -1.0f;
	float turned = 0;
	for (size_t i = 0; i < count; i++)
	{
		const vec2 before = points[(i + 1) % count] - points[i];
		const vec2 after = points[(i + 2) % count] - points[(i + 1) % count];
		if (before == vec2(0))
			return Error{std::format("has the point {}, {} twice", points[i].x, points[i].y)};
		const float angle = std::atan2(Cross(before, after), glm::dot(before, after)) * way;
		if (angle < -1e-3f)
			return Error{std::format("has a dent at {}, {}. Make it of several without dents",
				points[(i + 1) % count].x, points[(i + 1) % count].y)};
		turned += angle;
	}
	if (turned > 6.5f)
		return Error{"goes around more than once"};
	return {};
}

std::vector<vec2> OutlineAround(std::vector<vec2> points, size_t most)
{
	std::ranges::sort(points, [](vec2 a, vec2 b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
	const auto [first, last] = std::ranges::unique(points);
	points.erase(first, last);
	if (points.size() < 3)
		return points;
	// Along the lower side to the right, then along the upper one back.
	std::vector<vec2> outline;
	for (int side = 0; side < 2; side++)
	{
		const size_t start = outline.size();
		for (const vec2& point : points)
		{
			while (outline.size() >= start + 2 &&
				   Cross(outline.back() - outline[outline.size() - 2], point - outline.back()) <= 0)
				outline.pop_back();
			outline.push_back(point);
		}
		outline.pop_back(); // The other side begins with it.
		std::ranges::reverse(points);
	}
	const auto lostWithout = [&](size_t i)
	{
		const vec2 before = outline[(i + outline.size() - 1) % outline.size()],
				   after = outline[(i + 1) % outline.size()];
		return std::abs(Cross(outline[i] - before, after - before));
	};
	const float nothing = std::abs(TwiceTheArea(outline)) * 1e-5f; // What only rounding has moved off a straight line.
	while (outline.size() > 3)
	{
		size_t least = 0;
		for (size_t i = 1; i < outline.size(); i++)
			if (lostWithout(i) < lostWithout(least))
				least = i;
		if (outline.size() <= most && lostWithout(least) > nothing)
			break;
		outline.erase(outline.begin() + static_cast<std::ptrdiff_t>(least));
	}
	return outline;
}

} // namespace Engine
