#pragma once
// Points on a plane, joined to triangles: how much each of them counts at a place. Inside of a triangle its three
// corners count, by how near they are; outside of all, what lies nearest on their border.
#include "Engine/Math/Math.h"

#include <array>
#include <span>
#include <utility>
#include <vector>

namespace Engine
{

class BlendPlane
{
public:
	BlendPlane() = default;
	explicit BlendPlane(std::span<const vec2> points);

	// One for each point. They add up to 1.
	void FindShares(vec2 at, std::vector<float>& shares) const;
	const std::vector<std::array<size_t, 3>>& Triangles() const { return m_Triangles; }
	const std::vector<std::pair<size_t, size_t>>& Edges() const { return m_Edges; } // Of the triangles, each once.

private:
	std::vector<vec2> m_Points;
	std::vector<std::array<size_t, 3>> m_Triangles;
	std::vector<std::pair<size_t, size_t>> m_Edges; // Points that lie on a line have only these.
};

} // namespace Engine
