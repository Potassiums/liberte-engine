#pragma once
// The joints of a character, and how they stand. Joints are no entities: a crowd has thousands of them, and nearly
// always one only wants to see them.
#include "Engine/Assets/Mesh.h"

#include <span>

namespace Engine
{

struct SkeletonJoint
{
	std::string Name; // Once in a skeleton: clips and meshes find their joints by it, also those from other files.
	int Parent = -1;  // Comes before its children.
	Placement Rest;   // Relative to its parent, when nothing moves it.
};

struct Skeleton
{
	static constexpr const char* s_AssetKind = "Skeleton";
	std::vector<SkeletonJoint> Joints;

	int Find(std::string_view name) const; // -1: there is none.
};

// Which joint of the skeleton each joint of a mesh is; -1: there is none of that name.
std::vector<int> BindSkin(std::span<const SkinJoint> joints, const Skeleton& skeleton);
// What takes the vertices of a mesh along with a joint. Without the joint they stay as they were bound.
mat4 PlaceOf(const SkinJoint& joint, int number, std::span<const mat4> places);
// Around all of the mesh. `otherwise` for one whose vertices follow nothing.
Bounds BoxOf(std::span<const SkinJoint> joints, std::span<const int> numbers, std::span<const mat4> places,
	const Bounds& otherwise);

} // namespace Engine
