#include "Engine/Math/TriangleTree.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace Engine
{

constexpr uint32_t MostInLeaf = 4;

Ray Transformed(const Ray& ray, const mat4& matrix)
{
	return {vec3(matrix * vec4(ray.From, 1)), mat3(matrix) * ray.Direction};
}

std::optional<RayHit> HitTriangle(const Ray& ray, vec3 a, vec3 b, vec3 c, HitSides sides)
{
	const vec3 ab = b - a, ac = c - a;
	const vec3 normal = glm::cross(ab, ac); // Twice as long as the triangle is large.
	const float against = -glm::dot(ray.Direction, normal);
	if (against == 0 || !std::isfinite(against) || (sides == HitSides::Front && against < 0) ||
		(sides == HitSides::Back && against > 0))
		return {};
	const vec3 from = ray.From - a, turned = glm::cross(from, ray.Direction);
	const float distance = glm::dot(from, normal) / against;
	const float alongAc = -glm::dot(ab, turned) / against, alongAb = glm::dot(ac, turned) / against;
	if (!(distance >= 0) || alongAb < 0 || alongAc < 0 || alongAb + alongAc > 1)
		return {};
	return RayHit{0, distance, against > 0};
}

bool HitBox(const Ray& ray, const Bounds& box, float& enter, float& leave)
{
	enter = 0;
	leave = std::numeric_limits<float>::infinity();
	if (box.IsEmpty())
		return false;
	for (int axis = 0; axis < 3; axis++)
	{
		if (ray.Direction[axis] == 0)
		{
			if (ray.From[axis] < box.Min[axis] || ray.From[axis] > box.Max[axis])
				return false;
			continue;
		}
		const float one = (box.Min[axis] - ray.From[axis]) / ray.Direction[axis];
		const float two = (box.Max[axis] - ray.From[axis]) / ray.Direction[axis];
		enter = std::max(enter, std::min(one, two));
		leave = std::min(leave, std::max(one, two));
	}
	// A box may be as flat as the triangle in it, so what rounding does to the two numbers must not lose it.
	return enter <= leave * (1 + 1e-5f);
}

TriangleTree::TriangleTree(std::span<const vec3> positions, std::span<const uint32_t> indices)
{
	const auto count = static_cast<uint32_t>(indices.size() / 3);
	if (count == 0)
		return;
	std::vector<Bounds> boxes(count);
	std::vector<vec3> centers(count);
	for (uint32_t i = 0; i < count; i++)
	{
		for (uint32_t corner = 0; corner < 3; corner++)
			boxes[i].Add(positions[indices[i * 3 + corner]]);
		const vec3 center = boxes[i].Center();
		centers[i] = std::isfinite(center.x + center.y + center.z) ? center : vec3(0); // Or they could not be sorted.
	}
	m_Order.resize(count);
	std::iota(m_Order.begin(), m_Order.end(), 0u);
	m_Nodes.reserve(count);
	m_Nodes.push_back({{}, 0, count});
	for (size_t at = 0; at < m_Nodes.size(); at++) // Grows meanwhile.
	{
		Node node = m_Nodes[at];
		Bounds middles;
		for (uint32_t i = node.First; i < node.First + node.Count; i++)
		{
			node.Box.Add(boxes[m_Order[i]]);
			middles.Add(centers[m_Order[i]]);
		}
		if (node.Count > MostInLeaf)
		{
			// Half of them to each side, across the axis along which they lie farthest apart.
			const vec3 size = middles.HalfSize();
			const int axis = size.x >= size.y && size.x >= size.z ? 0 : size.y >= size.z ? 1 : 2;
			const uint32_t half = node.Count / 2;
			const auto first = m_Order.begin() + node.First;
			std::nth_element(first, first + half, first + node.Count,
				[&](uint32_t a, uint32_t b) { return centers[a][axis] < centers[b][axis]; });
			const Node left{{}, node.First, half}, right{{}, node.First + half, node.Count - half};
			node.First = static_cast<uint32_t>(m_Nodes.size());
			node.Count = 0;
			m_Nodes.push_back(left);
			m_Nodes.push_back(right);
		}
		m_Nodes[at] = node;
	}
}

std::optional<RayHit> TriangleTree::Hit(std::span<const vec3> positions, std::span<const uint32_t> indices,
	const Ray& ray, HitSides sides, float farthest) const
{
	std::optional<RayHit> best;
	if (m_Nodes.empty())
		return best;
	struct Open
	{
		uint32_t Node;
		float Enter;
	};
	// Each level halves the triangles, so 32 levels are more than there can be; each leaves one node open.
	std::array<Open, 64> open;
	size_t count = 0;
	float enter = 0, leave = 0;
	if (HitBox(ray, m_Nodes.front().Box, enter, leave))
		open[count++] = {0, enter};
	while (count > 0)
	{
		const Open next = open[--count];
		if (next.Enter > farthest)
			continue;
		const Node& node = m_Nodes[next.Node];
		for (uint32_t i = node.First; i < node.First + node.Count; i++)
		{
			const uint32_t triangle = m_Order[i];
			const std::span<const uint32_t> corner = indices.subspan(size_t(triangle) * 3, 3);
			std::optional<RayHit> hit =
				HitTriangle(ray, positions[corner[0]], positions[corner[1]], positions[corner[2]], sides);
			if (!hit || hit->Distance > farthest)
				continue;
			hit->Triangle = triangle;
			farthest = hit->Distance;
			best = hit;
		}
		if (node.Count > 0)
			continue;
		float enters[2] = {0, 0};
		const bool isHit[2] = {HitBox(ray, m_Nodes[node.First].Box, enters[0], leave),
			HitBox(ray, m_Nodes[node.First + 1].Box, enters[1], leave)};
		// The nearer one is looked at first, because what is found there spares the other.
		const uint32_t nearer = enters[0] <= enters[1] ? 0 : 1;
		for (const uint32_t child : {1 - nearer, nearer})
			if (isHit[child])
				open[count++] = {node.First + child, enters[child]};
	}
	return best;
}

} // namespace Engine
