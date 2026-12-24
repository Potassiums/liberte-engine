#pragma once
// Makes Jolt hold together what the joints of a world hold. PhysicsWorld goes through it in every step, when the bodies
// are where the world has them.
#include "Engine/Physics/JointShape.h"
#include "Engine/Physics/JoltTypes.h"
#include "Engine/PluginApi/PhysicsView.h"

#include <Jolt/Physics/Constraints/TwoBodyConstraint.h>
#include <Jolt/Physics/PhysicsSystem.h>

#include <map>
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

namespace Engine
{

class PhysicsJoints
{
public:
	class Host // Who has the bodies.
	{
	public:
		struct Side
		{
			JPH::Body* Solid = nullptr; // Null: there is none, and it has been told why.
			vec3 Position{0.0f};        // Where its entity is in the world.
			quat Rotation{1.0f, 0.0f, 0.0f, 0.0f};
		};
		virtual Side SideOf(Entity thing) = 0;
		virtual mat4 PlaceOf(Entity entity) = 0;
		virtual void Say(Entity entity, std::string_view what) = 0; // Once.

	protected:
		~Host() = default;
	};

	PhysicsJoints(World& world, Host& host);
	~PhysicsJoints();
	PhysicsJoints(const PhysicsJoints&) = delete;
	PhysicsJoints& operator=(const PhysicsJoints&) = delete;

	uint32_t CountHeld() const;
	void Gather();                // Something was added, taken away or put below something else.
	void LetGo(JPH::Body& solid); // Before it goes. What held it does so again when it is back.
	// Between the bodies' own changes and Jolt's step.
	void Update(JPH::PhysicsSystem& system, bool isFlat, float seconds);
	// After it. `part`: how long the parts were in which Jolt did it.
	void Tell(float part);
	std::span<const JointBreak> Breaks() const { return m_Breaks; }

private:
	class Pairs;
	struct Frame // Seen from a body, wherever that is.
	{
		vec3 At{0.0f};
		vec3 Axis{0.0f};
		vec3 Normal{0.0f};
	};
	struct Link
	{
		Entity At = Entity::None;
		JointEnds Ends;
		bool HasEnds = false;
		Joint Made; // As it was taken in or written last.
		bool IsNew = true;
		bool IsBroken = false;
		// How the two stood to each other when the joint came to be. It stays like that when one of them is made anew.
		bool HasFrames = false;
		Frame Own, Other;
		float Length = 0;
		JointShape Shape; // Only its Kind and limits hold for longer than that.
		JPH::Ref<JPH::TwoBodyConstraint> Held;
		JPH::Body* Solids[2] = {}; // The other one and its own. The other may be Jolt's fixed one.
		uint64_t Pair = 0;         // Those that pass through each other because of it. 0: none.
		size_t Group = 0;          // Of all that hangs together by joints.
	};

	void Forget(Link& link); // How it stood.
	void Release(Link& link);
	bool Prepare(Link& link, const Joint& joint, bool isFlat);
	void Hold(Link& link, const Joint& joint, uint32_t order);
	void Drive(Link& link, const Joint& joint, float seconds);
	static void Wake(JPH::PhysicsSystem& system, const Link& link);
	// When another joint holds or lets go.
	void FindGroups();
	void Steady();
	void SetSprings();
	void WakeGroups();

	World& m_World;
	Host& m_Host;
	JPH::PhysicsSystem* m_System = nullptr;
	std::vector<std::unique_ptr<Link>> m_Links; // In the order in which the world has them.
	std::unordered_multimap<JPH::Body*, Link*> m_ByBody;
	std::unordered_map<JPH::Body*, JPH::Vec3> m_Steadied; // How easy they are to turn by themselves.
	JPH::Ref<Pairs> m_Pairs;
	std::vector<JointBreak> m_Breaks;
	bool m_HasGroups = false;    // Until another joint holds or lets go.
	std::vector<bool> m_IsAwake; // For each group.
};

} // namespace Engine
