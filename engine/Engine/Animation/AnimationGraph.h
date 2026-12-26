#pragma once
// What a character does, as nodes: clips, mixtures of clips by a number, and machines whose states follow each other
// by conditions. What the Animation Graph and the State Machine show and change, and what an Animator with a Graph
// plays (GraphPlayer.h). docs/ANIMATION.md tells how the whole of it works.
//
// It is flat: all nodes, states and transitions lie in one list each, and each says what it belongs to. A state has
// nodes of its own, with an Output of its own, among which can be machines again.
#include "Engine/Animation/Formula.h"
#include "Engine/Assets/Asset.h"
#include "Engine/Core/Json.h"
#include "Engine/Math/Math.h"
#include "Engine/Reflect/Type.h"

#include <span>

namespace Engine
{

enum class GraphNodeKind : uint8_t
{
	Output,
	Clip,
	Blend1D,
	Blend2D,
	StateMachine,
	Switch,
	OneShot,
	Sequence,
	Speed,
	LookAt,
	TwoBoneIK,
	Parameter,
	Expression,
	Count
};
void Describe(EnumBuilder<GraphNodeKind>& type);

struct GraphNode
{
	uint32_t Id = 0; // Once in a graph, also among states and transitions. Never 0.
	GraphNodeKind Kind = GraphNodeKind::Output;
	uint32_t State = 0; // Whose nodes it belongs to. 0: those of the graph itself.
	std::string Label;  // The user's name for it. Empty: that of its kind.
	vec2 Position{0.0f};
	// By name: what each input is as long as no wire comes in, and what is chosen. GraphNodes.h knows the names, and
	// what counts for those that are missing.
	Json Values = Json::MakeObject();
	AssetId Clip;             // Of Clip.
	std::vector<vec2> Points; // Of the two blends: where the input 1, 2, ... is played alone. Blend1D uses X only.
	std::string Parameter;    // Of Parameter: its name.
	std::string Code;         // Of Expression.
	std::string Joint;        // Of LookAt, and of TwoBoneIK the first of three: its name in the skeleton.
	uint32_t First = 0;       // Of StateMachine: the state it begins with. 0: it has none.
	vec2 EntryPosition{-260.0f, 0.0f};
	vec2 AnyPosition{-260.0f, 120.0f};
	bool IsFolded = false;
	bool operator==(const GraphNode&) const = default;
};
void Describe(StructBuilder<GraphNode>& type);

struct GraphWire // From the one thing that comes out of a node.
{
	uint32_t From = 0;
	uint32_t To = 0;
	std::string Input;
	bool operator==(const GraphWire&) const = default;
};
void Describe(StructBuilder<GraphWire>& type);

struct GraphState
{
	uint32_t Id = 0;
	uint32_t Machine = 0; // The Id of a StateMachine.
	std::string Name;
	vec2 Position{0.0f};
	bool StartsAgain = true; // Its clips begin anew when it is entered. Else they go on where they were left.
	bool operator==(const GraphState&) const = default;
};
void Describe(StructBuilder<GraphState>& type);

enum class TransitionWait : uint8_t
{
	Condition,
	Finished, // The state it leaves has played to its end.
};
void Describe(EnumBuilder<TransitionWait>& type);

enum class TransitionMoment : uint8_t
{
	BeforeTheEnd, // So that the change is complete when the clip ends.
	AtTheEnd,
};
void Describe(EnumBuilder<TransitionMoment>& type);

enum class TransitionCurve : uint8_t
{
	Smooth,
	Linear,
};
void Describe(EnumBuilder<TransitionCurve>& type);

struct GraphTransition
{
	uint32_t Id = 0;
	uint32_t Machine = 0;
	uint32_t From = 0; // A state. 0: whichever it is in.
	uint32_t To = 0;
	TransitionWait Wait = TransitionWait::Condition;
	std::string Condition;
	TransitionMoment When = TransitionMoment::BeforeTheEnd;
	float Seconds = 0.2f;
	TransitionCurve Curve = TransitionCurve::Smooth;
	int Priority = 1; // Of several that could be taken, the one with the lowest number is.
	bool IsOff = false;
	bool operator==(const GraphTransition&) const = default;
};
void Describe(StructBuilder<GraphTransition>& type);

enum class ParameterKind : uint8_t
{
	Number,
	Switch,
	Trigger, // On for one step, then off again by itself.
	Vec3,
	Quat, // How something is turned.
};
void Describe(EnumBuilder<ParameterKind>& type);

struct GraphParameter
{
	std::string Name; // Once in a graph, whatever the case.
	ParameterKind Kind = ParameterKind::Number;
	float Start = 0;
	float Min = 0, Max = 0; // Of a number. The same: no limits.
	std::string Unit;
	vec3 StartVec3{0.0f}; // These two in place of Start.
	quat StartQuat{1.0f, 0.0f, 0.0f, 0.0f};
	bool HasLimits() const { return Min < Max; }
	bool operator==(const GraphParameter&) const = default;
};
void Describe(StructBuilder<GraphParameter>& type);

struct AnimationGraph
{
	static constexpr const char* s_AssetKind = "AnimationGraph";
	static constexpr size_t s_MostPoints = 16;
	static constexpr int s_Deepest = 8; // Machines in states of machines.

	std::vector<GraphNode> Nodes; // The last one lies on top.
	std::vector<GraphWire> Wires;
	std::vector<GraphState> States;
	std::vector<GraphTransition> Transitions;
	std::vector<GraphParameter> Parameters;

	AnimationGraph(); // With nothing but the Output.

	GraphNode* Find(uint32_t id);
	const GraphNode* Find(uint32_t id) const { return const_cast<AnimationGraph*>(this)->Find(id); }
	GraphState* FindState(uint32_t id);
	const GraphState* FindState(uint32_t id) const { return const_cast<AnimationGraph*>(this)->FindState(id); }
	GraphTransition* FindTransition(uint32_t id);
	const GraphTransition* FindTransition(uint32_t id) const
	{
		return const_cast<AnimationGraph*>(this)->FindTransition(id);
	}
	const GraphParameter* FindParameter(std::string_view name) const; // Whatever the case.
	const GraphNode* OutputOf(uint32_t state) const;                  // 0: of the graph itself.
	uint32_t FreeId() const;                                          // Higher than all there are.
	std::string FreeStateName(uint32_t machine, const std::string& wish) const;
	std::string FreeParameterName(const std::string& wish) const;

	const GraphWire* WireInto(uint32_t node, std::string_view input) const;
	bool Leads(uint32_t from, uint32_t to) const; // Along the wires, however far. Also from a node to itself.
	// In place of the wire that came in there. Says why if it cannot be: then nothing is changed.
	Result<void> Connect(const GraphWire& wire);
	bool Disconnect(uint32_t to, std::string_view input);

	// A state with an Output. The first one of a machine is the one it begins with.
	uint32_t AddState(uint32_t machine, const std::string& name, vec2 position);
	// Nodes, states and transitions, with everything that is in them or hangs on them. An Output stays as long as what
	// it belongs to. With `mend` a wire that led on from a node begins where its first pose came from.
	void Remove(std::span<const uint32_t> ids, bool mend = false);
	// Of a blend or a sequence: the inputs after it, with their wires, move up by one.
	void RemoveInput(uint32_t node, size_t input);
	// Everywhere it is used, too.
	void RenameParameter(std::string_view name, const std::string& now);
	bool operator==(const AnimationGraph&) const = default;
};
void Describe(StructBuilder<AnimationGraph>& type);

// What makes no sense in it: values that do not fit, wires that lead nowhere or in a circle, a state without an Output.
Result<void> CheckAnimationGraph(const AnimationGraph& graph);

struct GraphProblem
{
	uint32_t Id = 0; // Of a node, a state or a transition.
	std::string Message;
};
// What keeps parts of it from working, but not the rest: a condition with a mistake in it, a node without a clip.
std::vector<GraphProblem> ProblemsOf(const AnimationGraph& graph);

// What formulas in it may speak of. In conditions there is also `time`, the seconds since the state was entered.
std::vector<FormulaName> FormulaNamesOf(const AnimationGraph& graph, bool isCondition);

// A node with everything as it is from the start.
GraphNode MakeGraphNode(GraphNodeKind kind, vec2 position = vec2(0));

struct Animator;
// Does what the motions of the Animator do, to go on from there: a state for each, a switch for each to get into it.
AnimationGraph AnimationGraphOf(const Animator& animator);

AssetImporter MakeAnimationGraphImporter(); // .animationgraph

} // namespace Engine
