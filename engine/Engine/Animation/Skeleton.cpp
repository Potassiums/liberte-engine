#include "Engine/Animation/Skeleton.h"

namespace Engine
{

int Skeleton::Find(std::string_view name) const
{
	for (size_t i = 0; i < Joints.size(); i++)
		if (Joints[i].Name == name)
			return static_cast<int>(i);
	return -1;
}

std::vector<int> BindSkin(std::span<const SkinJoint> joints, const Skeleton& skeleton)
{
	std::vector<int> numbers;
	for (const SkinJoint& joint : joints)
		numbers.push_back(skeleton.Find(joint.Name));
	return numbers;
}

mat4 PlaceOf(const SkinJoint& joint, int number, std::span<const mat4> places)
{
	return number < 0 ? mat4(1.0f) : MultiplyPlaces(places[static_cast<size_t>(number)], joint.JointFromMesh);
}

Bounds BoxOf(std::span<const SkinJoint> joints, std::span<const int> numbers, std::span<const mat4> places,
	const Bounds& otherwise)
{
	Bounds box;
	for (size_t i = 0; i < joints.size(); i++)
	{
		if (joints[i].Box.IsEmpty())
			continue;
		if (numbers[i] < 0)
			box.Add(otherwise); // Roughly: it is around all vertices that stay.
		else
			box.Add(Transformed(joints[i].Box, places[static_cast<size_t>(numbers[i])]));
	}
	return box.IsEmpty() ? otherwise : box;
}

} // namespace Engine
