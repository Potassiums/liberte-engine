#pragma once
// How large the nodes and states of an Animation Graph are on the canvas and where their sockets sit, in points: for
// the canvas that draws them, and to put them in order without one.
#include "Engine/Animation/AnimationGraph.h"

#include <span>

namespace Engine::Editor
{

inline constexpr float s_GraphTitleHeight = 26;
inline constexpr vec2 s_StateSize{168, 46}, s_EntrySize{74, 34};

struct GraphRow
{
	enum class What : uint8_t
	{
		Clip,   // Which one it is.
		Joint,  // The one that is turned, or that a limb begins with.
		Time,   // How far through it the character is.
		Track,  // The places of a blend along its line,
		Plane,  // or on its plane.
		Input,  // One of InputsOf.
		More,   // For one pose more.
		Choice, // One of GraphNodeInfo::Choices.
		State,  // The one that a machine is in.
		Name,   // Of a parameter.
		Code,
		Result, // Of a formula.
	};
	What Is = What::Input;
	size_t Index = 0;
	float Y = 0, Height = 0; // From the node's top.
	bool HasWire = false;    // Of an input.
};

struct GraphShape
{
	vec2 Size{0.0f};
	std::vector<GraphRow> Rows;
	float YOfInput(size_t index) const;
	static constexpr float YOfOutput() { return s_GraphTitleHeight / 2; }
};
GraphShape ShapeOf(const AnimationGraph& graph, const GraphNode& node);

// The nodes of a state, or with 0 of the graph itself, in columns that lead to its Output. `ids` empty: all of them.
void ArrangeNodes(AnimationGraph& graph, uint32_t state, std::span<const uint32_t> ids = {});
// The states of a machine: how many changes they are from the first one is how far they stand from it.
void ArrangeStates(AnimationGraph& graph, uint32_t machine);
void ArrangeAll(AnimationGraph& graph);

} // namespace Engine::Editor
