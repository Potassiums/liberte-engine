#pragma once
// Finds which of many triangles a ray hits first, without trying them all: boxes in boxes around them.
#include "Engine/Math/Bounds.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace Engine
{

struct Ray
{
	vec3 From{0.0f};
	vec3 Direction{0.0f, 0.0f, -1.0f}; // Of any length: distances are counted in it.
};
// The ray, seen from a thing whose matrix this is the inverse of. Distances along it stay the same.
Ray Transformed(const Ray& ray, const mat4& matrix);

struct RayHit
{
	uint32_t Triangle = 0;
	float Distance = 0;
	bool IsFront = true; // Its corners go counter-clockwise from where the ray comes.
};

// Which sides of a triangle a ray meets.
enum class HitSides : uint8_t
{
	Both,
	Front,
	Back,
};

std::optional<RayHit> HitTriangle(const Ray& ray, vec3 a, vec3 b, vec3 c, HitSides sides);
// From where to where the ray is in the box. False: it misses it. A ray that begins inside enters at 0.
bool HitBox(const Ray& ray, const Bounds& box, float& enter, float& leave);

class TriangleTree
{
public:
	TriangleTree() = default;
	// Three indices for each triangle. Positions and indices are not kept, and have to be the same later on.
	TriangleTree(std::span<const vec3> positions, std::span<const uint32_t> indices);

	// The first one between 0 and `farthest`.
	std::optional<RayHit> Hit(std::span<const vec3> positions, std::span<const uint32_t> indices, const Ray& ray,
		HitSides sides, float farthest = std::numeric_limits<float>::infinity()) const;

private:
	struct Node
	{
		Bounds Box;
		uint32_t First = 0; // Of its triangles; without any, its first child, which the second follows.
		uint32_t Count = 0;
	};
	std::vector<Node> m_Nodes;
	std::vector<uint32_t> m_Order; // The triangles, those of a node beside each other.
};

} // namespace Engine
