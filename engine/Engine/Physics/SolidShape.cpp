#include "Engine/Physics/SolidShape.h"

#include <algorithm>
#include <format>
#include <limits>

namespace Engine
{

namespace
{

Result<void> Check(const SolidShape& shape, float smallest)
{
	if (!IsSound(shape.Position) || !IsSound(shape.Half) || !IsSound(vec3(shape.Radius, shape.Straight, 0)) ||
		!std::ranges::all_of(shape.Points, [](vec2 point) { return IsSound(vec3(point, 0)); }))
		return Error{"its Collider has a size or a place that nothing can have"};
	if (smallest >= s_SmallestSolid)
		return {};
	return Error{std::format("its Collider is too small to be solid: {:.4g} m", smallest)};
}

} // namespace

Result<SolidShape> Measure(const Collider& collider, const mat4& place, bool isFlat)
{
	const Placement placement = FromMatrix(place);
	const vec3 scale = placement.Scale, size = glm::abs(scale);
	SolidShape out;
	out.Shape = collider.Shape;
	out.Position = placement.Position + placement.Rotation * (scale * collider.Center);
	out.Rotation = placement.Rotation;
	if (isFlat)
		out.Position.z = 0;
	// Two boxes push each other apart along the way that is the shortest. In a flat scene that must never be out of the
	// plane, so everything is at least as deep as it is wide.
	const auto depthOf = [&](vec2 half) { return isFlat ? std::max(half.x, half.y) : collider.Size.z * size.z / 2; };

	float smallest = 0;
	switch (collider.Shape)
	{
	case ColliderShape::Box:
		out.Half = collider.Size * size / 2.0f;
		out.Half.z = depthOf(vec2(out.Half));
		smallest = std::min({out.Half.x, out.Half.y, out.Half.z});
		break;
	case ColliderShape::Sphere:
	case ColliderShape::Capsule:
	{
		const bool isSphere = collider.Shape == ColliderShape::Sphere;
		const float across = isFlat ? size.x : std::max(size.x, size.z);
		out.Radius = collider.Radius * (isSphere ? std::max(across, size.y) : across);
		out.Straight = isSphere ? 0 : collider.Height * size.y / 2 - out.Radius;
		if (!(out.Straight >= s_SmallestSolid))
		{
			out.Shape = ColliderShape::Sphere;
			out.Straight = 0;
		}
		smallest = out.Radius;
		break;
	}
	case ColliderShape::Polygon:
	{
		vec2 low(std::numeric_limits<float>::max()), high(std::numeric_limits<float>::lowest());
		for (const vec2& point : collider.Points)
		{
			out.Points.push_back(point * vec2(scale));
			low = glm::min(low, out.Points.back());
			high = glm::max(high, out.Points.back());
		}
		const vec2 half = (high - low) / 2.0f;
		out.Half = vec3(half, depthOf(half));
		smallest = std::min({out.Half.x, out.Half.y, out.Half.z});
		break;
	}
	case ColliderShape::Tiles:
		return Error{"Tiles are only for a Collider beside a TileMap"};
	}
	if (const Result<void> good = Check(out, smallest); !good)
		return good.GetError();
	return out;
}

} // namespace Engine
