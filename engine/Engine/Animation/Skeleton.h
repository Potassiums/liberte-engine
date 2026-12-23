#pragma once
// The joints of a character, and how they stand. Joints are no entities: a crowd has thousands of them, and nearly
// always one only wants to see them.
#include "Engine/Assets/Asset.h"
#include "Engine/Math/Math.h"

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

using Pose = std::vector<Placement>; // For each joint, relative to its parent.

Pose RestPose(const Skeleton& skeleton);
// `pose` goes this far toward the other, 0 to 1.
void Blend(Pose& pose, const Pose& other, float share);
// Where each joint is in the model.
void PlaceJoints(const Skeleton& skeleton, const Pose& pose, std::span<mat4> places);

} // namespace Engine
