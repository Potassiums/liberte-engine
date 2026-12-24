#include "Engine/Physics/JointShape.h"

#include "Engine/Physics/SolidShape.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>

namespace Engine
{

namespace
{

constexpr float s_HalfTurn = std::numbers::pi_v<float>;

// The nearest with a Body, from there upwards. What is below a Character belongs to that.
Entity BodyAbove(const World& world, Entity entity)
{
	for (Entity at = entity; at != Entity::None && !world.Has<Character>(at); at = world.ParentOf(at))
		if (world.Has<Body>(at))
			return at;
	return Entity::None;
}
bool CanMove(const World& world, Entity entity)
{
	const Body* body = entity == Entity::None ? nullptr : world.TryGet<Body>(entity);
	return body && body->Kind == BodyKind::Dynamic;
}

vec3 RightAngleTo(const vec3& axis)
{
	const vec3 size = glm::abs(axis);
	const vec3 other = size.x <= size.y && size.x <= size.z ? vec3(1, 0, 0)
					   : size.z <= size.y                   ? vec3(0, 0, 1)
															: vec3(0, 1, 0);
	return glm::normalize(glm::cross(axis, other));
}

} // namespace

Result<JointEnds> FindEnds(const World& world, Entity entity, const Joint& joint)
{
	JointEnds ends;
	ends.Own = BodyAbove(world, entity);
	if (ends.Own == Entity::None)
		return Error{"its Joint holds nothing, because neither it nor anything above it has a Body"};
	if (joint.Other)
	{
		ends.Hook = world.Find(joint.Other);
		if (ends.Hook == Entity::None)
			return Error{"its Joint holds nothing, because its Other is not there"};
		const std::string& name = world.NameOf(ends.Hook);
		for (Entity at = ends.Hook; at != Entity::None; at = world.ParentOf(at))
			if (world.Has<Character>(at))
				return Error{std::format("its Joint cannot hold \"{}\", because a Character goes where it is steered. "
										 "Its Other has to have a Body or a Collider",
					name)};
		ends.Other = BodyAbove(world, ends.Hook);
		if (ends.Other == Entity::None && world.Has<Collider>(ends.Hook))
			ends.Other = ends.Hook;
		if (ends.Other == Entity::None)
			return Error{
				std::format("its Joint cannot hold \"{}\", which has neither a Body nor a Collider. Without an "
							"Other it is held by the world",
					name)};
		if (ends.Other == ends.Own)
			return Error{std::format(
				"its Joint would hold \"{}\" to itself. Its Other has to be on another Body", world.NameOf(ends.Own))};
	}
	if (!CanMove(world, ends.Own) && !CanMove(world, ends.Other))
		return Error{"its Joint does nothing, because none of those it holds has a Dynamic Body"};
	return ends;
}

Result<JointShape> MeasureJoint(const Joint& joint, const mat4& place, const mat4& hook, bool isFlat, float length)
{
	JointShape out;
	out.Kind = joint.Kind;
	out.At = out.OtherAt = vec3(place * vec4(joint.Position, 1));
	if (!IsSound(out.At))
		return Error{"its Joint is nowhere where anything can be"};
	out.HasLimits = joint.HasLimits && joint.Kind != JointKind::Fixed;
	if (joint.Kind == JointKind::Distance)
	{
		out.OtherAt = vec3(hook * vec4(joint.OtherPosition, 1));
		if (isFlat)
			out.OtherAt.z = out.At.z;
		const vec3 way = out.OtherAt - out.At;
		if (!IsSound(out.OtherAt))
			return Error{"the other end of its Joint is nowhere where anything can be"};
		const float now = glm::length(way);
		if (now > 0)
			out.Axis = way / now;
		if (length < 0)
			length = now;
		out.Least = out.Most = length;
		if (joint.HasLimits)
		{
			out.Most = joint.Most > 0 ? joint.Most : length;
			out.Least = std::clamp(joint.Least, 0.0f, out.Most);
		}
		out.Normal = RightAngleTo(out.Axis);
		return out;
	}

	const bool turns = joint.Kind == JointKind::Hinge || joint.Kind == JointKind::Ball;
	vec3 axis = mat3(place) * joint.Axis;
	// In a mirror a door opens the other way round.
	if (turns && glm::determinant(mat3(place)) < 0)
		axis = -axis;
	if (isFlat && turns)
		axis = {0, 0, joint.Kind == JointKind::Hinge && axis.z < 0 ? -1 : 1};
	else if (isFlat)
		axis.z = 0;
	const float size = glm::length(axis);
	if (joint.Kind != JointKind::Fixed)
	{
		if (!(size > 1e-12f) || !std::isfinite(size))
			return Error{isFlat ? "the Axis of its Joint has no length in the plane of X and Y, where everything in a "
								  "flat scene is"
								: "the Axis of its Joint has no length"};
		out.Axis = axis / size;
	}
	out.Normal = RightAngleTo(out.Axis);
	if (!out.HasLimits)
		return out;

	out.Least = joint.Least;
	out.Most = joint.Most;
	if (joint.Kind == JointKind::Ball)
	{
		out.Most = std::clamp(glm::radians(joint.Most), 0.0f, s_HalfTurn);
		out.Least = -out.Most;
		if (!isFlat)
			return out;
		out.Kind = JointKind::Hinge;
	}
	else if (joint.Kind == JointKind::Hinge)
	{
		out.Least = std::clamp(glm::radians(joint.Least), -s_HalfTurn, 0.0f);
		out.Most = std::clamp(glm::radians(joint.Most), 0.0f, s_HalfTurn);
	}
	if (out.Least == out.Most && !(joint.Frequency > 0 && joint.Kind != JointKind::Ball))
		out.Kind = JointKind::Fixed;
	return out;
}

} // namespace Engine
