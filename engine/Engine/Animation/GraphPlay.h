#pragma once
// How an Animation Graph stands while a character plays it. GraphPlayer fills it; whoever wants to know what goes on,
// as the editor does while a game runs, reads it.
#include "Engine/Core/Id.h"
#include "Engine/Math/Math.h"

#include <cstdint>
#include <vector>

namespace Engine
{

struct GraphShare // Of a clip or an aim, in what comes of it.
{
	int Aim = -1; // In GraphPlay::Aims: it takes part in the pose that this one turns a joint of. -1: in no such.
	float Weight = 0;
};

struct GraphClipPlay // A clip that takes part in how the character stands.
{
	AssetId Clip; // Null: as the skeleton rests.
	float Seconds = 0;
	float Weight = 0; // All of them add up to 1.
	int Aim = -1;     // As in GraphShare. A clip that goes into several poses is there once for each.
};

// A LookAt that turns its joint just now, or a TwoBoneIK that bends its limb. What comes into the node is mixed first,
// then that is done, and then it takes part in what lies further on.
struct GraphAimPlay
{
	uint32_t Node = 0;
	vec3 Target{0.0f}; // In the world.
	float Strength = 0;
	// Of a TwoBoneIK, in the world as well.
	quat Turn{1.0f, 0.0f, 0.0f, 0.0f};
	vec3 Pole{0.0f};
	float TurnStrength = 0;
	std::vector<GraphShare> Into; // Only of aims that come before it in the list.
};

struct GraphNodePlay
{
	uint32_t Node = 0;
	float Weight = 0; // Its part in how the character stands. 0: it is not to be seen now.
	float Phase = 0;  // Of clips and blends: how far through the round. Of others: how far their change has come.
	float Value = 0;  // What a Parameter or an Expression gives; what set off a OneShot.
	vec3 Vec3{0.0f};  // What a Parameter of one of these kinds gives.
	quat Quat{1.0f, 0.0f, 0.0f, 0.0f};
	int At = 0;      // Of a Sequence: which pose is played. Of a OneShot: 0 waits, 1 plays, 2 goes back.
	int Before = -1; // Of a Sequence: which one is fading out. -1: none.
	bool HasBegun = false;
	bool HasEnded = false;     // Of clips and blends: in the last step it came to the end of the round.
	std::vector<float> Shares; // Of its poses, in the order of its inputs.
};

struct GraphStay // In a state of a machine.
{
	uint32_t State = 0;
	uint32_t Transition = 0; // That led there. 0: it began there.
	float Seconds = 0;
	float Faded = 1; // How far it has come in, 0 to 1.
	float FadeSeconds = 0;
	bool IsSmooth = true;
	float Share = 1; // Of the machine.
	// Where its clips are in GraphPlay::Clips.
	size_t FirstClip = 0, ClipCount = 0;
	size_t FirstAim = 0, AimCount = 0; // The same in GraphPlay::Aims.
	// The state was entered again while this stay was fading out: it stands still as it was then.
	bool IsHeld = false;
	std::vector<GraphClipPlay> Held; // Aim: in HeldAims. -1: in whatever the machine goes into.
	std::vector<GraphAimPlay> HeldAims;
};

struct GraphMachinePlay
{
	uint32_t Node = 0;
	std::vector<GraphStay> Stays; // The newest last: that is the state it is in.
};

struct GraphPlay
{
	uint64_t Program = 0; // Which one the lists belong to.
	bool HasBegun = false;
	uint32_t Chance = 0;
	// A state to go to or a transition to take in the next step, whatever the conditions say. That is for whoever tries
	// a graph out: a game sets parameters.
	uint32_t Asked = 0;
	std::vector<GraphNodePlay> Nodes; // In the order of the graph's.
	std::vector<GraphMachinePlay> Machines;
	std::vector<GraphClipPlay> Clips;
	std::vector<GraphAimPlay> Aims;

	const GraphNodePlay* Find(uint32_t node) const
	{
		for (const GraphNodePlay& each : Nodes)
			if (each.Node == node)
				return &each;
		return nullptr;
	}
	const GraphMachinePlay* FindMachine(uint32_t node) const
	{
		for (const GraphMachinePlay& each : Machines)
			if (each.Node == node)
				return &each;
		return nullptr;
	}
};

} // namespace Engine
