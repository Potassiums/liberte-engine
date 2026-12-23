#include "Engine/Animation/Skeleton.h"

#include <cassert>

namespace Engine
{

int Skeleton::Find(std::string_view name) const
{
	for (size_t i = 0; i < Joints.size(); i++)
		if (Joints[i].Name == name)
			return static_cast<int>(i);
	return -1;
}

Pose RestPose(const Skeleton& skeleton)
{
	Pose pose;
	pose.reserve(skeleton.Joints.size());
	for (const SkeletonJoint& joint : skeleton.Joints)
		pose.push_back(joint.Rest);
	return pose;
}

void Blend(Pose& pose, const Pose& other, float share)
{
	assert(pose.size() == other.size());
	for (size_t i = 0; i < pose.size(); i++)
	{
		pose[i].Position = glm::mix(pose[i].Position, other[i].Position, share);
		pose[i].Rotation = MixRotations(pose[i].Rotation, other[i].Rotation, share);
		pose[i].Scale = glm::mix(pose[i].Scale, other[i].Scale, share);
	}
}

void PlaceJoints(const Skeleton& skeleton, const Pose& pose, std::span<mat4> places)
{
	assert(pose.size() == skeleton.Joints.size() && places.size() == pose.size());
	for (size_t i = 0; i < pose.size(); i++)
	{
		const mat4 local = ToMatrix(pose[i]);
		const int parent = skeleton.Joints[i].Parent;
		places[i] = parent < 0 ? local : MultiplyPlaces(places[static_cast<size_t>(parent)], local);
	}
}

} // namespace Engine
