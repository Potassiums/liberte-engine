#include "Engine/Physics/PhysicsJoints.h"

#include <Jolt/Physics/Collision/GroupFilter.h>
#include <Jolt/Physics/Constraints/DistanceConstraint.h>
#include <Jolt/Physics/Constraints/FixedConstraint.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include <Jolt/Physics/Constraints/PointConstraint.h>
#include <Jolt/Physics/Constraints/SliderConstraint.h>
#include <Jolt/Physics/Constraints/SwingTwistConstraint.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>
#include <utility>

namespace Engine
{

namespace
{

constexpr float s_HalfTurn = std::numbers::pi_v<float>;
// A motor that goes to a Target slows down so that it is there after some tenths of a second, and does not overshoot.
constexpr float s_Nearing = 10;         // Of what is left, in a second.
constexpr float s_ThereTurned = 0.005f; // In radians. It may fall asleep there.
constexpr float s_ThereMoved = 0.001f;  // In metres.
// A chain passes on from link to link what pulls at it, one link in each round of Jolt's solver. With its usual 10 and
// 2 a door springs back from its limit, and a chain becomes longer. Only what joints hold together takes more.
// Decision 127 has what was measured.
constexpr uint32_t s_VelocityRounds = 24;
constexpr uint32_t s_PlaceRounds = 12;
// A small ball that is held by long arms on both sides is far easier to turn than to move. The rounds then only spin
// it, and a chain of such balls tears for good. So what is held by several joints resists being turned at least like
// this part of its mass would, as far from its middle as it is held. For boxes and balls that are held within
// themselves it is more anyway: 1/3 and 2/5. Decision 130 has what was measured.
constexpr float s_LeastTurning = 0.2f;

// What decides how two bodies stand to each other: with another one of these it is another joint.
bool IsSameJoint(const Joint& a, const Joint& b)
{
	return a.Kind == b.Kind && a.Other == b.Other && a.Position == b.Position && a.Axis == b.Axis &&
		   a.OtherPosition == b.OtherPosition;
}
bool HasSameLimits(const Joint& a, const Joint& b)
{
	return a.HasLimits == b.HasLimits && a.Least == b.Least && a.Most == b.Most && a.Frequency == b.Frequency &&
		   a.Damping == b.Damping && a.Collides == b.Collides;
}
bool HasSameMotor(const Joint& a, const Joint& b)
{
	return a.Motor == b.Motor && a.Speed == b.Speed && a.Target == b.Target && a.Strength == b.Strength;
}

// A point that is seen from the place of a body, seen from its middle.
JPH::Vec3 FromMiddle(const JPH::Body& solid, const vec3& at)
{
	return ToJolt(at) - (solid.GetShape() ? solid.GetShape()->GetCenterOfMass() : JPH::Vec3::sZero());
}
// How much a body resists being turned around an axis that goes through a point, both seen from its middle: the
// inverse, so that 0 is one that nothing turns.
float InverseInertia(const JPH::Body& solid, JPH::Vec3 point, JPH::Vec3 axis)
{
	if (!solid.IsDynamic())
		return 0;
	const JPH::MotionProperties& motion = *solid.GetMotionProperties();
	const float turning = axis.Dot(motion.GetLocalSpaceInverseInertia().Multiply3x3(axis));
	if (!(turning > 0))
		return 0;
	const float away = point.LengthSq() - point.Dot(axis) * point.Dot(axis);
	return 1 / (1 / turning + away / motion.GetInverseMass());
}

} // namespace

// Which bodies pass through each other because a joint holds them.
class PhysicsJoints::Pairs final : public JPH::GroupFilter
{
public:
	static uint64_t KeyOf(const JPH::Body& a, const JPH::Body& b)
	{
		const uint64_t first = a.GetID().GetIndex(), second = b.GetID().GetIndex();
		return (std::min(first, second) + 1) << 32 | (std::max(first, second) + 1);
	}
	bool CanCollide(const JPH::CollisionGroup& a, const JPH::CollisionGroup& b) const override
	{
		const uint64_t first = a.GetSubGroupID(), second = b.GetSubGroupID();
		return !Counts.contains((std::min(first, second) + 1) << 32 | (std::max(first, second) + 1));
	}

	std::map<uint64_t, int> Counts; // Several joints can hold the same two.
};

PhysicsJoints::PhysicsJoints(World& world, Host& host)
	: m_World(world),
	  m_Host(host)
{
	PrepareJolt(); // It gives out the memory for all that is Jolt's.
	m_Pairs = new Pairs();
}
PhysicsJoints::~PhysicsJoints() = default;

uint32_t PhysicsJoints::CountHeld() const
{
	return static_cast<uint32_t>(
		std::ranges::count_if(m_Links, [](const std::unique_ptr<Link>& link) { return link->Held != nullptr; }));
}

void PhysicsJoints::Gather()
{
	std::vector<Entity> now;
	std::as_const(m_World).Each<Joint>([&](Entity entity, const Joint&) { now.push_back(entity); });
	std::ranges::reverse(now); // A world goes through its components from the newest to the oldest.
	std::vector<std::unique_ptr<Link>> before = std::exchange(m_Links, {});
	std::unordered_map<Entity, size_t> places;
	for (size_t i = 0; i < before.size(); i++)
		places.emplace(before[i]->At, i);
	for (const Entity entity : now)
	{
		std::unique_ptr<Link> link;
		if (const auto found = places.find(entity); found != places.end())
			link = std::move(before[found->second]);
		else
		{
			link = std::make_unique<Link>();
			link->At = entity;
		}
		link->HasEnds = false; // Looked for again, but as long as they are the same it holds on.
		m_Links.push_back(std::move(link));
	}
	// In the order they had, because what is let go wakes up, and what wakes up first is moved first.
	for (const std::unique_ptr<Link>& link : before)
		if (link)
			Release(*link);
}

void PhysicsJoints::Release(Link& link)
{
	if (!link.Held)
		return;
	m_HasGroups = false;
	m_System->RemoveConstraint(link.Held);
	Wake(*m_System, link);
	link.Held = nullptr;
	for (JPH::Body*& solid : link.Solids)
	{
		const auto [first, last] = m_ByBody.equal_range(solid);
		for (auto at = first; at != last; ++at)
			if (at->second == &link)
			{
				m_ByBody.erase(at);
				break;
			}
		solid = nullptr;
	}
	if (link.Pair)
		if (const auto pair = m_Pairs->Counts.find(link.Pair); --pair->second == 0)
			m_Pairs->Counts.erase(pair);
	link.Pair = 0;
}

void PhysicsJoints::LetGo(JPH::Body& solid)
{
	m_Steadied.erase(&solid);
	const auto [first, last] = m_ByBody.equal_range(&solid);
	std::vector<Link*> links;
	for (auto at = first; at != last; ++at)
		links.push_back(at->second);
	std::ranges::sort(links, {}, [](const Link* link) { return link->Held->GetConstraintPriority(); });
	for (Link* link : links)
		Release(*link);
}

void PhysicsJoints::Forget(Link& link)
{
	Release(link);
	link.HasFrames = false;
}

void PhysicsJoints::Wake(JPH::PhysicsSystem& system, const Link& link)
{
	for (const JPH::Body* solid : link.Solids)
		if (solid && !solid->IsStatic())
			system.GetBodyInterfaceNoLock().ActivateBody(solid->GetID());
}

void PhysicsJoints::Update(JPH::PhysicsSystem& system, bool isFlat, float seconds)
{
	m_System = &system;
	m_Breaks.clear();
	const World::Lookup<Joint> joints(m_World);
	uint32_t order = 0;
	for (const std::unique_ptr<Link>& held : m_Links)
	{
		Link& link = *held;
		order++;
		// The world is ours to change. A Lookup only gives out what is not to be changed.
		Joint& joint = const_cast<Joint&>(*joints.TryGet(link.At));
		if (const Result<void> good = CheckJoint(joint); !good)
		{
			m_Host.Say(link.At,
				"its Joint was set to something that it cannot be, and has been put back: " + good.GetError().Message);
			const bool isBroken = joint.IsBroken || link.IsNew; // There is nothing to put back yet.
			joint = link.Made;
			joint.IsBroken = isBroken;
		}
		link.IsNew = false;
		if (joint.IsBroken)
		{
			link.IsBroken = true;
			Forget(link);
			continue;
		}
		if (link.IsBroken || !IsSameJoint(joint, link.Made))
		{
			link.IsBroken = false;
			link.HasEnds = false;
			Forget(link);
		}
		else if (!HasSameLimits(joint, link.Made))
			Release(link);
		const bool hasSameMotor = HasSameMotor(joint, link.Made);
		link.Made = joint;
		if (!link.HasEnds)
		{
			const Result<JointEnds> ends = FindEnds(m_World, link.At, joint);
			if (!ends)
			{
				// What it held is gone, as somebody shot away what a lamp hung from. That is no mistake.
				if (link.HasFrames && joint.Other && m_World.Find(joint.Other) == Entity::None)
					joint.IsBroken = link.IsBroken = true;
				else
					m_Host.Say(link.At, ends.GetError().Message);
				Forget(link);
				continue;
			}
			link.HasEnds = true;
			if (!(*ends == link.Ends))
				Forget(link);
			link.Ends = *ends;
		}
		if (!link.Held)
		{
			if (!Prepare(link, joint, isFlat))
				continue;
			Hold(link, joint, order);
		}
		if (link.Held->GetConstraintPriority() != order)
			link.Held->SetConstraintPriority(order);
		if (!hasSameMotor)
			Wake(system, link);
		Drive(link, joint, seconds);
	}
	WakeGroups();
}

void PhysicsJoints::FindGroups()
{
	std::unordered_map<const JPH::Body*, size_t> numbers;
	std::vector<size_t> above; // For each body another one of its group, or itself.
	const auto topOf = [&](size_t number)
	{
		while (above[number] != number)
			number = above[number] = above[above[number]];
		return number;
	};
	for (const std::unique_ptr<Link>& link : m_Links)
	{
		if (!link->Held)
			continue;
		std::optional<size_t> group;
		for (const JPH::Body* solid : link->Solids)
			if (solid->IsDynamic()) // What hangs from the same wall does not hang together.
			{
				const auto [found, isNew] = numbers.try_emplace(solid, above.size());
				if (isNew)
					above.push_back(found->second);
				if (group)
					above[topOf(found->second)] = topOf(*group);
				group = found->second;
			}
		if (!group) // Its body was made Kinematic since it was found, and may become Dynamic again.
			group = above.emplace_back(above.size());
		link->Group = *group;
	}
	for (const std::unique_ptr<Link>& link : m_Links)
		if (link->Held)
			link->Group = topOf(link->Group);
	m_IsAwake.resize(above.size());
	m_HasGroups = true;
}

void PhysicsJoints::Steady()
{
	for (const auto& [solid, inverse] : m_Steadied)
		solid->GetMotionPropertiesUnchecked()->SetInverseInertia(
			inverse, solid->GetMotionPropertiesUnchecked()->GetInertiaRotation());
	m_Steadied.clear();
	for (auto first = m_ByBody.begin(), last = first; first != m_ByBody.end(); first = last)
	{
		JPH::Body& solid = *first->first;
		last = m_ByBody.equal_range(&solid).second;
		if (!solid.IsDynamic() || std::next(first) == last) // What hangs alone swings as heavy as it is.
			continue;
		JPH::MotionProperties& motion = *solid.GetMotionPropertiesUnchecked();
		const JPH::Quat turned = motion.GetInertiaRotation();
		const JPH::Vec3 before = motion.GetInverseInertiaDiagonal();
		JPH::Vec3 inverse = before; // 0 where it cannot turn.
		for (auto at = first; at != last; ++at)
		{
			const Link& link = *at->second;
			const JPH::Vec3 point =
				turned.Conjugated() * FromMiddle(solid, link.Solids[1] == &solid ? link.Own.At : link.Other.At);
			for (int axis = 0; axis < 3; axis++)
			{
				const float away = point.LengthSq() - point[axis] * point[axis];
				if (inverse[axis] * s_LeastTurning * away > motion.GetInverseMass())
					inverse.SetComponent(axis, motion.GetInverseMass() / (s_LeastTurning * away));
			}
		}
		if (inverse == before)
			continue;
		motion.SetInverseInertia(inverse, turned);
		m_Steadied.emplace(&solid, before);
	}
}

// Jolt would take what turns around its own middle for the frequency of a hinge. A flap at its edge is four times as
// slow to turn, and would hang down far.
void PhysicsJoints::SetSprings()
{
	for (const std::unique_ptr<Link>& link : m_Links)
	{
		if (!link->Held || link->Shape.Kind != JointKind::Hinge || !link->Shape.HasLimits ||
			!(link->Made.Frequency > 0))
			continue;
		const auto inverseOf = [](const JPH::Body& solid, const Frame& frame)
		{ return InverseInertia(solid, FromMiddle(solid, frame.At), ToJolt(frame.Axis)); };
		const float inverse = inverseOf(*link->Solids[0], link->Other) + inverseOf(*link->Solids[1], link->Own);
		const float swing = 2 * s_HalfTurn * link->Made.Frequency;
		if (inverse > 0)
			static_cast<JPH::HingeConstraint&>(*link->Held)
				.SetLimitsSpringSettings(JPH::SpringSettings(JPH::ESpringMode::StiffnessAndDamping,
					swing * swing / inverse, 2 * link->Made.Damping * swing / inverse));
	}
}

// Jolt wakes only whom a joint holds directly, so waking goes through a chain by one link in each step. A joint between
// two that sleep holds nothing in that step, and all that is awake below it falls. So they wake together.
void PhysicsJoints::WakeGroups()
{
	if (!m_HasGroups)
	{
		FindGroups();
		Steady();
		SetSprings();
	}
	std::fill(m_IsAwake.begin(), m_IsAwake.end(), false);
	for (const std::unique_ptr<Link>& link : m_Links)
		if (link->Held && (link->Solids[0]->IsActive() || link->Solids[1]->IsActive()))
			m_IsAwake[link->Group] = true;
	for (const std::unique_ptr<Link>& link : m_Links)
		if (link->Held && m_IsAwake[link->Group])
			for (const JPH::Body* solid : link->Solids)
				if (solid->IsDynamic() && !solid->IsActive())
					m_System->GetBodyInterfaceNoLock().ActivateBody(solid->GetID());
}

bool PhysicsJoints::Prepare(Link& link, const Joint& joint, bool isFlat)
{
	const Host::Side own = m_Host.SideOf(link.Ends.Own);
	Host::Side other;
	other.Solid = &JPH::Body::sFixedToWorld;
	if (link.Ends.Other != Entity::None)
		other = m_Host.SideOf(link.Ends.Other);
	if (!own.Solid || !other.Solid)
		return false;
	link.Solids[0] = other.Solid;
	link.Solids[1] = own.Solid;

	const mat4 hook = link.Ends.Hook == Entity::None ? mat4(1) : m_Host.PlaceOf(link.Ends.Hook);
	const Result<JointShape> shape =
		MeasureJoint(joint, m_Host.PlaceOf(link.At), hook, isFlat, link.HasFrames ? link.Length : -1);
	if (!shape)
	{
		m_Host.Say(link.At, shape.GetError().Message);
		link.Solids[0] = link.Solids[1] = nullptr;
		return false;
	}
	link.Shape = *shape;
	if (link.HasFrames)
		return true;

	const auto inPlane = [&](vec3 point)
	{
		if (isFlat)
			point.z = 0;
		return point;
	};
	const auto seenFrom = [&](const Host::Side& side, const vec3& at)
	{
		const quat back = glm::inverse(side.Rotation);
		return Frame{back * (inPlane(at) - inPlane(side.Position)), back * shape->Axis, back * shape->Normal};
	};
	link.Own = seenFrom(own, shape->At);
	if (link.Ends.Other == Entity::None)
		link.Other = {inPlane(shape->OtherAt), shape->Axis, shape->Normal};
	else
		link.Other = seenFrom(other, shape->OtherAt);
	link.Length = glm::distance(shape->At, shape->OtherAt);
	link.HasFrames = true;
	return true;
}

void PhysicsJoints::Hold(Link& link, const Joint& joint, uint32_t order)
{
	JPH::Body& other = *link.Solids[0];
	JPH::Body& own = *link.Solids[1];
	const JPH::Vec3 otherAt = FromMiddle(other, link.Other.At), ownAt = FromMiddle(own, link.Own.At);
	const JPH::Vec3 otherAxis = ToJolt(link.Other.Axis), ownAxis = ToJolt(link.Own.Axis);
	const JPH::Vec3 otherNormal = ToJolt(link.Other.Normal), ownNormal = ToJolt(link.Own.Normal);
	const JPH::SpringSettings spring(JPH::ESpringMode::FrequencyAndDamping, joint.Frequency, joint.Damping);
	const auto make = [&](auto settings)
	{
		settings.mSpace = JPH::EConstraintSpace::LocalToBodyCOM;
		settings.mConstraintPriority = order;
		settings.mNumVelocityStepsOverride = s_VelocityRounds;
		settings.mNumPositionStepsOverride = s_PlaceRounds;
		link.Held = settings.Create(other, own);
	};
	const JointShape& shape = link.Shape;
	switch (shape.Kind)
	{
	case JointKind::Fixed:
	{
		JPH::FixedConstraintSettings settings;
		settings.mPoint1 = otherAt;
		settings.mPoint2 = ownAt;
		settings.mAxisX1 = otherAxis;
		settings.mAxisX2 = ownAxis;
		settings.mAxisY1 = otherNormal;
		settings.mAxisY2 = ownNormal;
		make(settings);
		break;
	}
	case JointKind::Hinge:
	{
		JPH::HingeConstraintSettings settings;
		settings.mPoint1 = otherAt;
		settings.mPoint2 = ownAt;
		settings.mHingeAxis1 = otherAxis;
		settings.mHingeAxis2 = ownAxis;
		settings.mNormalAxis1 = otherNormal;
		settings.mNormalAxis2 = ownNormal;
		if (shape.HasLimits)
		{
			settings.mLimitsMin = shape.Least;
			settings.mLimitsMax = shape.Most;
			settings.mLimitsSpringSettings = spring; // Until SetSprings.
		}
		make(settings);
		break;
	}
	case JointKind::Slider:
	{
		JPH::SliderConstraintSettings settings;
		settings.mPoint1 = otherAt;
		settings.mPoint2 = ownAt;
		settings.mSliderAxis1 = otherAxis;
		settings.mSliderAxis2 = ownAxis;
		settings.mNormalAxis1 = otherNormal;
		settings.mNormalAxis2 = ownNormal;
		if (shape.HasLimits)
		{
			settings.mLimitsMin = shape.Least;
			settings.mLimitsMax = shape.Most;
			settings.mLimitsSpringSettings = spring;
		}
		make(settings);
		break;
	}
	case JointKind::Ball:
		if (shape.HasLimits)
		{
			JPH::SwingTwistConstraintSettings settings;
			settings.mPosition1 = otherAt;
			settings.mPosition2 = ownAt;
			settings.mTwistAxis1 = otherAxis;
			settings.mTwistAxis2 = ownAxis;
			settings.mPlaneAxis1 = otherNormal;
			settings.mPlaneAxis2 = ownNormal;
			settings.mNormalHalfConeAngle = settings.mPlaneHalfConeAngle = shape.Most;
			settings.mTwistMinAngle = -s_HalfTurn;
			settings.mTwistMaxAngle = s_HalfTurn;
			make(settings);
		}
		else
		{
			JPH::PointConstraintSettings settings;
			settings.mPoint1 = otherAt;
			settings.mPoint2 = ownAt;
			make(settings);
		}
		break;
	case JointKind::Distance:
	{
		JPH::DistanceConstraintSettings settings;
		settings.mPoint1 = otherAt;
		settings.mPoint2 = ownAt;
		settings.mMinDistance = shape.Least;
		settings.mMaxDistance = shape.Most;
		settings.mLimitsSpringSettings = spring;
		make(settings);
		break;
	}
	}
	m_HasGroups = false;
	m_System->AddConstraint(link.Held);
	for (JPH::Body* solid : link.Solids)
		if (solid != &JPH::Body::sFixedToWorld) // It never goes, and may hold everything.
			m_ByBody.emplace(solid, &link);
	if (!joint.Collides && link.Ends.Other != Entity::None)
	{
		link.Pair = Pairs::KeyOf(other, own);
		m_Pairs->Counts[link.Pair]++;
		for (JPH::Body* solid : link.Solids)
			solid->SetCollisionGroup(JPH::CollisionGroup(m_Pairs, 0, solid->GetID().GetIndex()));
	}
	Wake(*m_System, link);
}

void PhysicsJoints::Drive(Link& link, const Joint& joint, float seconds)
{
	const bool turns = link.Shape.Kind == JointKind::Hinge && joint.Kind == JointKind::Hinge;
	if (!turns && link.Shape.Kind != JointKind::Slider)
		return;
	const auto drive = [&](auto& held, float now, float there, const auto& setSpeed)
	{
		if (joint.Motor == JointMotor::Off)
		{
			held.SetMotorState(JPH::EMotorState::Off);
			return;
		}
		const float scale = turns ? glm::radians(1.0f) : 1.0f;
		float speed = joint.Speed * scale;
		bool wants = speed != 0;
		if (joint.Motor == JointMotor::Target)
		{
			float left = joint.Target * scale;
			if (link.Shape.HasLimits)
				left = std::clamp(left, link.Shape.Least, link.Shape.Most);
			left -= now;
			if (turns && !link.Shape.HasLimits)
				left = std::remainder(left, 2 * s_HalfTurn); // The shorter way round.
			wants = std::abs(left) > there;
			const float most = speed == 0 ? std::numeric_limits<float>::max() : std::abs(speed);
			speed = std::clamp(left * std::min(s_Nearing, seconds > 0 ? 0.5f / seconds : 0), -most, most);
		}
		held.GetMotorSettings().SetForceLimit(joint.Strength);
		held.GetMotorSettings().SetTorqueLimit(joint.Strength);
		setSpeed(speed);
		held.SetMotorState(JPH::EMotorState::Velocity);
		// What goes slowly would fall asleep on its way.
		if (wants)
			Wake(*m_System, link);
	};
	if (turns)
	{
		auto& hinge = static_cast<JPH::HingeConstraint&>(*link.Held);
		drive(
			hinge, hinge.GetCurrentAngle(), s_ThereTurned, [&](float speed) { hinge.SetTargetAngularVelocity(speed); });
	}
	else
	{
		auto& slider = static_cast<JPH::SliderConstraint&>(*link.Held);
		drive(slider, slider.GetCurrentPosition(), s_ThereMoved, [&](float speed) { slider.SetTargetVelocity(speed); });
	}
}

void PhysicsJoints::Tell(float part)
{
	const World::Lookup<Joint> joints(m_World);
	for (const std::unique_ptr<Link>& held : m_Links)
	{
		Link& link = *held;
		if (!link.Held || !(link.Solids[0]->IsActive() || link.Solids[1]->IsActive()))
			continue;
		Joint& joint = const_cast<Joint&>(*joints.TryGet(link.At));
		const JPH::TwoBodyConstraint& constraint = *link.Held;
		JPH::Vec3 push = JPH::Vec3::sZero(), turn = JPH::Vec3::sZero(); // In kg m/s and kg m²/s.
		float travel = 0;
		switch (constraint.GetSubType())
		{
		case JPH::EConstraintSubType::Fixed:
		{
			const auto& fixed = static_cast<const JPH::FixedConstraint&>(constraint);
			push = fixed.GetTotalLambdaPosition();
			turn = fixed.GetTotalLambdaRotation();
			break;
		}
		case JPH::EConstraintSubType::Hinge:
		{
			const auto& hinge = static_cast<const JPH::HingeConstraint&>(constraint);
			push = hinge.GetTotalLambdaPosition();
			const JPH::Vector<2> across = hinge.GetTotalLambdaRotation();
			turn = {across[0], across[1], hinge.GetTotalLambdaRotationLimits() + hinge.GetTotalLambdaMotor()};
			travel = glm::degrees(hinge.GetCurrentAngle());
			break;
		}
		case JPH::EConstraintSubType::Slider:
		{
			const auto& slider = static_cast<const JPH::SliderConstraint&>(constraint);
			const JPH::Vector<2> across = slider.GetTotalLambdaPosition();
			push = {across[0], across[1], slider.GetTotalLambdaPositionLimits() + slider.GetTotalLambdaMotor()};
			turn = slider.GetTotalLambdaRotation();
			travel = slider.GetCurrentPosition();
			break;
		}
		case JPH::EConstraintSubType::Distance:
			push = {static_cast<const JPH::DistanceConstraint&>(constraint).GetTotalLambdaPosition(), 0, 0};
			break;
		case JPH::EConstraintSubType::Point:
			push = static_cast<const JPH::PointConstraint&>(constraint).GetTotalLambdaPosition();
			break;
		case JPH::EConstraintSubType::SwingTwist:
		{
			const auto& ball = static_cast<const JPH::SwingTwistConstraint&>(constraint);
			push = ball.GetTotalLambdaPosition();
			turn = {ball.GetTotalLambdaTwist(), ball.GetTotalLambdaSwingY(), ball.GetTotalLambdaSwingZ()};
			break;
		}
		default:
			break;
		}
		const auto placeOf = [](const JPH::Body& solid, const Frame& frame)
		{ return FromJolt(solid.GetPosition()) + FromJolt(solid.GetRotation()) * frame.At; };
		const vec3 at = placeOf(*link.Solids[1], link.Own);
		if (joint.Kind == JointKind::Distance)
			travel = glm::distance(at, placeOf(*link.Solids[0], link.Other));
		else if (joint.Kind == JointKind::Ball && link.Shape.Kind == JointKind::Ball)
			travel = glm::degrees(std::acos(std::clamp(glm::dot(FromJolt(link.Solids[1]->GetRotation()) * link.Own.Axis,
														   FromJolt(link.Solids[0]->GetRotation()) * link.Other.Axis),
				-1.0f, 1.0f)));
		joint.Travel = travel;
		joint.Force = push.Length() / part;
		joint.Torque = turn.Length() / part;
		const bool breaks = (joint.BreakForce > 0 && joint.Force > joint.BreakForce) ||
							(joint.BreakTorque > 0 && joint.Torque > joint.BreakTorque);
		if (breaks)
		{
			joint.IsBroken = link.IsBroken = true;
			m_Breaks.push_back({link.At, at, joint.Force, joint.Torque});
			Forget(link);
		}
		link.Made = joint;
	}
}

} // namespace Engine
