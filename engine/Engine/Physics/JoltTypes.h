#pragma once
// Jolt's own types, for the files of Engine/Physics alone: everybody else sees Engine/PluginApi/PhysicsView.h.
#include "Engine/Math/Math.h"

// It has to come before anything else of Jolt's.
#include <Jolt/Jolt.h>

#include <Jolt/Physics/Body/Body.h>
#include <Jolt/Physics/Collision/Shape/Shape.h>

namespace Engine
{

// Jolt keeps a list of its types, once for the whole program. Before anything is made of any of them.
void PrepareJolt();

inline JPH::Vec3 ToJolt(const vec3& vector)
{
	return {vector.x, vector.y, vector.z};
}
inline JPH::Quat ToJolt(const quat& rotation)
{
	return {rotation.x, rotation.y, rotation.z, rotation.w};
}
inline vec3 FromJolt(JPH::Vec3Arg vector)
{
	return {vector.GetX(), vector.GetY(), vector.GetZ()};
}
inline quat FromJolt(JPH::QuatArg rotation)
{
	return {rotation.GetW(), rotation.GetX(), rotation.GetY(), rotation.GetZ()};
}

} // namespace Engine
