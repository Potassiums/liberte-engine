#pragma once
#include "Engine/Reflect/Type.h"
#include "Engine/World/Entity.h"

namespace Engine
{

class World;

// Where an entity is, relative to its parent. An entity without one is where its parent is.
struct Transform
{
	vec3 Position{0.0f};
	quat Rotation{1.0f, 0.0f, 0.0f, 0.0f};
	vec3 Scale{1.0f};
};
void Describe(StructBuilder<Transform>& type);

mat4 LocalMatrix(const Transform& transform);
// To the world, through all its parents.
mat4 WorldMatrix(const World& world, Entity entity);

} // namespace Engine
