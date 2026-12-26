#pragma once
// Plays an Animation Graph: from what the graph says and what the parameters of an Animator are it follows, step by
// step, which clips are to be seen at which moment and how much of each.
#include "Engine/Animation/Animation.h"
#include "Engine/Animation/AnimationGraph.h"
#include "Engine/Animation/Animator.h"
#include "Engine/Animation/BlendPlane.h"

#include <functional>
#include <memory>
#include <span>

namespace Engine
{

// A graph with everything looked up that would have to be searched for in each step.
struct GraphProgram
{
	struct Number // An input that takes one.
	{
		float Fixed = 0;
		int From = -1; // A node, in place of that.
	};
	struct Three // The same for a Vec3,
	{
		vec3 Fixed{0.0f};
		int From = -1;
	};
	struct Turn // and for a Quat.
	{
		quat Fixed{1.0f, 0.0f, 0.0f, 0.0f};
		int From = -1;
	};
	struct Node
	{
		GraphNodeKind Kind = GraphNodeKind::Output;
		std::vector<int> Poses; // Nodes, by their place in the list. -1: nothing goes in there.
		std::vector<Number> Numbers;
		std::vector<Three> Vectors;
		std::vector<Turn> Turns;
		std::vector<vec2> Points; // Of a blend along a line,
		BlendPlane Plane;         // and of one on a plane.
		AssetId Clip;
		std::string ClipName;
		int Parameter = -1;
		std::optional<Formula> Code;
		int Machine = -1;
		std::string Joint;               // Of a LookAt or a TwoBoneIK,
		vec3 Axis{0, 0, 1}, Up{0, 1, 0}; // and these of the first.
		bool Loops = true;               // Of a node that takes poses: one of them does.
		bool IsSynced = true, IsRandom = false, Holds = false;
	};
	struct Graph
	{
		int Output = -1;
		std::vector<int> Order; // Of its poses, each before those that go into it.
	};
	struct Change
	{
		uint32_t Id = 0;
		int To = 0;
		std::optional<Formula> Condition; // None: it waits for the end.
		bool IsBeforeTheEnd = true, IsSmooth = true;
		float Seconds = 0;
	};
	struct State
	{
		uint32_t Id = 0;
		std::string Name;
		bool StartsAgain = true;
		std::vector<Change> Changes; // In the order in which they are looked at.
	};
	struct Machine
	{
		uint32_t Node = 0;
		int First = -1; // A state.
	};

	uint64_t Key = 0; // Another one for each.
	std::shared_ptr<const AnimationGraph> Source;
	std::vector<Node> Nodes;   // As in the graph.
	std::vector<Graph> Graphs; // The graph itself, then those of the states in their order.
	std::vector<State> States;
	std::vector<Machine> Machines;

	explicit GraphProgram(std::shared_ptr<const AnimationGraph> graph);
};

class GraphPlayer // Keeps nothing but memory between two calls.
{
public:
	// Null: it cannot be read.
	using FindClip = std::function<const Animation*(AssetId clip)>;

	// `step` is noted with the events.
	void Advance(
		const GraphProgram& program, Animator& animator, float seconds, uint64_t step, const FindClip& findClip);
	// How the character stands before the game has begun.
	void Begin(const GraphProgram& program, const Animator& animator, GraphPlay& play, const FindClip& findClip);

private:
	struct Drive // By the round of a blend above it, in place of its own time.
	{
		bool IsOn = false;
		float From = 0, To = 0;
	};
	struct Scratch // Of a node, in this step.
	{
		float Before = 0; // Its weight one step ago.
		float Weight = 0;
		std::vector<GraphShare> Into; // What the weight is made of.
		float Rate = 0;               // Times the weight.
		float Length = -1;            // As LengthOf says, once somebody has asked.
		bool Leads = false;
		uint64_t Forgotten = 0; // By which Forget. A node can lie below another in more ways than one could go.
		Drive By;
	};
	struct Way // How a graph or a node is played.
	{
		std::span<const GraphShare> Into;
		float Share = 1; // Of that.
		float Rate = 1;
		bool Leads = true;   // It tells its events.
		bool GoesOn = false; // Its clips are not begun anew.
	};

	void Take(const GraphProgram& program, const Animator& animator, GraphPlay& play, const FindClip& findClip);
	void Run(float speed, float seconds);
	void RunGraph(size_t graph, const Way& way, const std::string& name);
	// Lets a node, or with -1 the resting skeleton, take part with a share of `into`.
	void Give(int node, std::span<const GraphShare> into, float share, float rate, bool leads, const Drive& by = {});
	void RunClip(size_t node, float rate, bool begins, const std::string& name);
	void RunBlend(size_t node, float rate, bool begins);
	void RunSwitch(size_t node, float rate, bool begins);
	void RunOneShot(size_t node, float rate, bool begins);
	void RunSequence(size_t node, float rate, bool begins);
	void RunAim(size_t node, float rate); // A LookAt or a TwoBoneIK.
	void RunMachine(size_t node, float rate, bool begins, bool goesOn);
	const GraphProgram::Change* FindChange(const GraphStay& stay, float rate);
	std::optional<GraphProgram::Change> FindAsked(uint32_t machine) const;
	void Enter(std::vector<GraphStay>& stays, const GraphProgram::Change& change);
	void Hold(GraphStay& stay) const;
	void PlayHeld(const GraphStay& stay, std::span<const GraphShare> into);
	int IndexOfState(uint32_t id) const;

	void Forget(int node); // It and all that goes into it begin anew.
	void ForgetBelow(size_t node);
	void ForgetState(size_t state);
	float NumberOf(const GraphProgram::Number& number) const;
	vec3 Vec3Of(const GraphProgram::Three& vector) const;
	quat QuatOf(const GraphProgram::Turn& turn) const;
	void FindShares(const GraphProgram::Node& node, std::vector<float>& shares) const;
	float LengthOf(int node);                // Of a round, at its own speed. 0: it has none that could be driven.
	float RemainingOf(int node, float rate); // Seconds to its end; of a loop, to the end of the round.
	float SecondsOf(AssetId clip) const;

	const GraphProgram* m_Program = nullptr;
	GraphPlay* m_Play = nullptr;
	const FindClip* m_FindClip = nullptr;
	Animator* m_Teller = nullptr; // Remembers events, if there is one.
	uint64_t m_Step = 0;
	float m_Seconds = 0;
	bool m_MayChange = true;     // From one state to another.
	std::vector<float> m_Values; // Of the parameters, and the time in a state.
	std::vector<Scratch> m_Scratch;
	uint64_t m_Forgets = 0;
	// Of the parameters. Nobody asks for those of another kind here, and these have a 0 in m_Values.
	std::vector<vec3> m_Vectors;
	std::vector<quat> m_Turns;
	std::vector<GraphClipPlay> m_ClipsBefore;
	std::vector<GraphAimPlay> m_AimsBefore;
};

} // namespace Engine
