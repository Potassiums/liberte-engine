#include "Engine/Animation/BlendPlane.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Engine
{

namespace
{

double Cross(dvec2 a, dvec2 b)
{
	return a.x * b.y - a.y * b.x;
}

// Whether d lies inside the circle through a, b and c, which go round to the left.
bool IsInCircle(dvec2 a, dvec2 b, dvec2 c, dvec2 d)
{
	a -= d;
	b -= d;
	c -= d;
	return glm::dot(a, a) * Cross(b, c) - glm::dot(b, b) * Cross(a, c) + glm::dot(c, c) * Cross(a, b) > 0;
}

} // namespace

BlendPlane::BlendPlane(std::span<const vec2> points)
	: m_Points(points.begin(), points.end())
{
	std::vector<size_t> own; // Of several at the same place only the first counts.
	for (size_t i = 0; i < points.size(); i++)
		if (std::ranges::none_of(own, [&](size_t other) { return points[other] == points[i]; }))
			own.push_back(i);
	if (own.size() < 2)
		return;
	dvec2 low(points[own[0]]), high = low;
	for (const size_t i : own)
	{
		low = glm::min(low, dvec2(points[i]));
		high = glm::max(high, dvec2(points[i]));
	}
	const double size = glm::length(high - low);

	double widest = 0; // Of all triangles, to tell whether the points lie on a line.
	for (const size_t i : own)
		for (const size_t j : own)
			for (const size_t k : own)
				widest = std::max(widest, Cross(dvec2(points[j] - points[i]), dvec2(points[k] - points[i])));
	if (widest < size * size * 1e-4)
	{
		const vec2 way(high - low);
		const bool isRising = std::ranges::none_of(
			own, [&](size_t i) { return Cross(dvec2(way), dvec2(points[i]) - low) > size * size * 1e-2; });
		const vec2 along = isRising ? way : vec2(way.x, -way.y);
		std::ranges::sort(own, {}, [&](size_t i) { return glm::dot(points[i], along); });
		for (size_t i = 0; i + 1 < own.size(); i++)
			m_Edges.push_back({own[i], own[i + 1]});
		return;
	}

	// The triangles in whose circle no other point lies. Points of a grid lie on one circle by the four, where any two
	// triangles would do: each is moved by a hair for that, so that there is one answer.
	std::vector<dvec2> moved(points.size());
	for (const size_t i : own)
		moved[i] = dvec2(points[i]) + size * 1e-6 * dvec2(std::sin(double(i) * 12.9898), std::cos(double(i) * 78.233));
	for (size_t i = 0; i < own.size(); i++)
		for (size_t j = i + 1; j < own.size(); j++)
			for (size_t k = j + 1; k < own.size(); k++)
			{
				std::array<size_t, 3> at{own[i], own[j], own[k]};
				const double area = Cross(moved[at[1]] - moved[at[0]], moved[at[2]] - moved[at[0]]);
				if (std::abs(area) < size * size * 1e-5) // Three on a line, as at the border of a grid.
					continue;
				if (area < 0)
					std::swap(at[1], at[2]);
				if (std::ranges::any_of(own,
						[&](size_t other)
						{
							return other != at[0] && other != at[1] && other != at[2] &&
								   IsInCircle(moved[at[0]], moved[at[1]], moved[at[2]], moved[other]);
						}))
					continue;
				m_Triangles.push_back(at);
				for (size_t side = 0; side < 3; side++)
				{
					const std::pair<size_t, size_t> edge = std::minmax(at[side], at[(side + 1) % 3]);
					if (std::ranges::find(m_Edges, edge) == m_Edges.end())
						m_Edges.push_back(edge);
				}
			}
}

void BlendPlane::FindShares(vec2 at, std::vector<float>& shares) const
{
	shares.assign(m_Points.size(), 0);
	if (m_Points.empty())
		return;
	for (const std::array<size_t, 3>& triangle : m_Triangles)
	{
		const dvec2 a(m_Points[triangle[0]]), b(m_Points[triangle[1]]), c(m_Points[triangle[2]]), p(at);
		const double area = Cross(b - a, c - a), ofA = Cross(b - p, c - p) / area, ofB = Cross(c - p, a - p) / area,
					 ofC = 1 - ofA - ofB;
		if (ofA < 0 || ofB < 0 || ofC < 0)
			continue;
		shares[triangle[0]] = static_cast<float>(ofA);
		shares[triangle[1]] = static_cast<float>(ofB);
		shares[triangle[2]] = static_cast<float>(ofC);
		return;
	}
	float nearest = std::numeric_limits<float>::max(), share = 0;
	std::pair<size_t, size_t> edge{0, 0};
	for (const auto& [from, to] : m_Edges)
	{
		const vec2 way = m_Points[to] - m_Points[from];
		const float along = std::clamp(glm::dot(at - m_Points[from], way) / glm::dot(way, way), 0.0f, 1.0f),
					away = glm::distance(at, m_Points[from] + way * along);
		if (away < nearest)
		{
			nearest = away;
			share = along;
			edge = {from, to};
		}
	}
	shares[edge.first] += 1 - share;
	shares[edge.second] += share;
}

} // namespace Engine
