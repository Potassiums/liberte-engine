#include "Engine/World/Transform.h"

#include "Engine/World/World.h"

namespace Engine
{

void Describe(StructBuilder<Transform>& type)
{
	type.Name("Transform").Note("Where the entity is, relative to its parent");
	type.Field("Position", &Transform::Position, {.Unit = "m"});
	type.Field("Rotation", &Transform::Rotation);
	type.Field("Scale", &Transform::Scale);
}

mat4 LocalMatrix(const Transform& transform)
{
	return ToMatrix({transform.Position, transform.Rotation, transform.Scale});
}

mat4 WorldMatrix(const World& world, Entity entity)
{
	mat4 matrix(1.0f);
	for (Entity at = entity; at != Entity::None; at = world.ParentOf(at))
		if (const Transform* transform = world.TryGet<Transform>(at))
			matrix = LocalMatrix(*transform) * matrix;
	return matrix;
}

} // namespace Engine
