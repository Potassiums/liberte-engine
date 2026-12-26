#include "Engine/Animation/AnimationGraph.h"

#include "Engine/Animation/Animation.h"
#include "Engine/Animation/Animator.h"
#include "Engine/Animation/GraphNodes.h"
#include "Engine/Assets/ContentFile.h"
#include "Engine/Core/Text.h"
#include "Engine/Reflect/Value.h"

#include <algorithm>
#include <cassert>
#include <cctype>
#include <cmath>
#include <format>
#include <set>

namespace Engine
{

void Describe(EnumBuilder<GraphNodeKind>& type)
{
	using K = GraphNodeKind;
	type.Name("GraphNodeKind")
		.Value("Output", K::Output)
		.Value("Clip", K::Clip)
		.Value("Blend1D", K::Blend1D)
		.Value("Blend2D", K::Blend2D)
		.Value("StateMachine", K::StateMachine)
		.Value("Switch", K::Switch)
		.Value("OneShot", K::OneShot)
		.Value("Sequence", K::Sequence)
		.Value("Speed", K::Speed)
		.Value("LookAt", K::LookAt)
		.Value("TwoBoneIK", K::TwoBoneIK)
		.Value("Parameter", K::Parameter)
		.Value("Expression", K::Expression);
}

void Describe(StructBuilder<GraphNode>& type)
{
	type.Name("GraphNode");
	type.Field("Id", &GraphNode::Id,
		{.Note = "By which wires and states name it. Once in a graph, also among states and transitions, never 0"});
	type.Field("Kind", &GraphNode::Kind, {.IsRequired = true});
	type.Field("State", &GraphNode::State, {.Note = "The state whose nodes it belongs to. 0: the graph itself"});
	type.Field("Label", &GraphNode::Label, {.Note = "Another title for it. Empty: that of its kind"});
	type.Field("Position", &GraphNode::Position, {.Note = "Of its upper left corner on the canvas, Y down"});
	type.Field("Values", &GraphNode::Values,
		{.Note = "An object: what its inputs are where no wire comes in, and what is chosen, as in {\"Speed\": 1.5, "
				 "\"Play\": \"Once\"}"});
	type.Field("Clip", &GraphNode::Clip, {.Note = "Of Clip: what it plays", .AssetKind = Animation::s_AssetKind});
	type.Field("Points", &GraphNode::Points,
		{.Note = "Of Blend1D and Blend2D: where the inputs 1, 2, ... are played alone, as in [[0, 0], [1.4, 0]]. "
				 "Blend1D uses the first number only"});
	type.Field("Parameter", &GraphNode::Parameter, {.Note = "Of Parameter: the name of the one it gives"});
	type.Field("Code", &GraphNode::Code, {.Note = "Of Expression: its formula"});
	type.Field("Joint", &GraphNode::Joint,
		{.Note = "The name of a joint, as in the skeleton. Of LookAt: the one it turns. Of TwoBoneIK: the one that the "
				 "limb begins with, such as a thigh or an upper arm"});
	type.Field("First", &GraphNode::First, {.Note = "Of StateMachine: the state it begins with"});
	type.Field("EntryPosition", &GraphNode::EntryPosition,
		{.Note = "Of StateMachine: where the box lies from which the arrow leads to the first state"});
	type.Field("AnyPosition", &GraphNode::AnyPosition,
		{.Note = "Of StateMachine: where the box lies from which the transitions out of any state lead"});
	type.Field("IsFolded", &GraphNode::IsFolded, {.Note = "Only its title is shown on the canvas"});
}

void Describe(StructBuilder<GraphWire>& type)
{
	type.Name("GraphWire").Note("As in [2, 1, \"Pose\"]: from what comes out of a node to an input").Row();
	type.Field("From", &GraphWire::From, {.Note = "The Id of a node", .IsRequired = true});
	type.Field("To", &GraphWire::To, {.Note = "The Id of a node", .IsRequired = true});
	type.Field("Input", &GraphWire::Input, {.IsRequired = true});
}

void Describe(StructBuilder<GraphState>& type)
{
	type.Name("GraphState");
	type.Field("Id", &GraphState::Id);
	type.Field("Machine", &GraphState::Machine, {.Note = "The StateMachine it is a state of", .IsRequired = true});
	type.Field("Name", &GraphState::Name, {.Note = "Once in a machine", .IsRequired = true});
	type.Field("Position", &GraphState::Position, {.Note = "Of its upper left corner on the canvas, Y down"});
	type.Field("StartsAgain", &GraphState::StartsAgain,
		{.Note = "Its clips begin anew whenever it is entered. Else they go on where they were left"});
}

void Describe(EnumBuilder<TransitionWait>& type)
{
	type.Name("TransitionWait")
		.Value("Condition", TransitionWait::Condition, "It is taken when its Condition holds")
		.Value("Finished", TransitionWait::Finished,
			"It is taken when the state has played to its end; of a loop, to the end of the round");
}

void Describe(EnumBuilder<TransitionMoment>& type)
{
	type.Name("TransitionMoment")
		.Value("BeforeTheEnd", TransitionMoment::BeforeTheEnd,
			"Early enough for the change to be complete when the clip ends")
		.Value("AtTheEnd", TransitionMoment::AtTheEnd, "When it has ended");
}

void Describe(EnumBuilder<TransitionCurve>& type)
{
	type.Name("TransitionCurve")
		.Value("Smooth", TransitionCurve::Smooth, "Begins and ends softly")
		.Value("Linear", TransitionCurve::Linear);
}

void Describe(StructBuilder<GraphTransition>& type)
{
	type.Name("GraphTransition");
	type.Field("Id", &GraphTransition::Id);
	type.Field("Machine", &GraphTransition::Machine, {.Note = "The StateMachine it belongs to", .IsRequired = true});
	type.Field("From", &GraphTransition::From, {.Note = "The state it leaves. 0: whichever it is in"});
	type.Field("To", &GraphTransition::To, {.Note = "The state it leads to", .IsRequired = true});
	type.Field("Wait", &GraphTransition::Wait, {.Note = "What it waits for"});
	type.Field("Condition", &GraphTransition::Condition,
		{.Note = "A formula that is on or off, with the graph's parameters in it: Speed > 0.1 and not Crouching. "
				 "`time` is how many seconds it has been in the state"});
	type.Field("When", &GraphTransition::When, {.Note = "Where Wait is Finished"});
	type.Field("Seconds", &GraphTransition::Seconds,
		{.Note = "How long it takes to fade over", .Unit = "s", .Min = 0, .Max = 60});
	type.Field("Curve", &GraphTransition::Curve);
	type.Field("Priority", &GraphTransition::Priority,
		{.Note = "Of several that could be taken in the same moment, the one with the lowest number is",
			.Min = 1,
			.Max = 99});
	type.Field("IsOff", &GraphTransition::IsOff, {.Note = "It is never taken"});
}

void Describe(EnumBuilder<ParameterKind>& type)
{
	type.Name("ParameterKind")
		.Value("Number", ParameterKind::Number)
		.Value("Switch", ParameterKind::Switch, "On or off")
		.Value("Trigger", ParameterKind::Trigger, "On for one step of the game, then off again by itself")
		.Value("Vec3", ParameterKind::Vec3, "Three numbers, as a place in the world for a LookAt")
		.Value("Quat", ParameterKind::Quat, "How something is turned, as a foot in the world for a TwoBoneIK");
}

void Describe(StructBuilder<GraphParameter>& type)
{
	type.Name("GraphParameter");
	type.Field("Name", &GraphParameter::Name,
		{.Note = "A letter, then letters, digits and _, so that formulas can use it", .IsRequired = true});
	type.Field("Kind", &GraphParameter::Kind);
	type.Field("Start", &GraphParameter::Start,
		{.Note = "What it is as long as nobody sets it. Of a switch 0 for off and 1 for on"});
	type.Field("Min", &GraphParameter::Min, {.Note = "Of a number. The same as Max: it has no limits"});
	type.Field("Max", &GraphParameter::Max);
	type.Field("Unit", &GraphParameter::Unit, {.Note = "Is shown behind the number"});
	type.Field("StartVec3", &GraphParameter::StartVec3,
		{.Note = "Of a Vec3: what it is as long as nobody sets it, in place of Start", .GoesWith = "Kind: Vec3"});
	type.Field("StartQuat", &GraphParameter::StartQuat, {.Note = "The same of a Quat", .GoesWith = "Kind: Quat"});
}

void Describe(StructBuilder<AnimationGraph>& type)
{
	type.Name("AnimationGraph");
	type.Field("Nodes", &AnimationGraph::Nodes,
		{.Note = "Of the graph itself and of all states in it. Each of those has exactly one Output"});
	type.Field("Wires", &AnimationGraph::Wires);
	type.Field("States", &AnimationGraph::States);
	type.Field("Transitions", &AnimationGraph::Transitions);
	type.Field("Parameters", &AnimationGraph::Parameters, {.Note = "What a game sets to say what the character does"});
	type.Check(CheckAnimationGraph);
}

// ---------------------------------------------------------------------------------------------------------------------

GraphNode MakeGraphNode(GraphNodeKind kind, vec2 position)
{
	const GraphNodeInfo& info = InfoOf(kind);
	GraphNode node;
	node.Kind = kind;
	node.Position = position;
	// All of them, so that another standard in a later version changes nothing that was made before.
	for (const GraphSocket& socket : info.Inputs)
		if (socket.Sort == GraphSort::Switch)
			node.Values.Set(socket.Name, false);
		else if (socket.Sort == GraphSort::Number)
			node.Values.Set(socket.Name, socket.Standard);
		else if (socket.Sort == GraphSort::Vec3)
			node.Values.Set(socket.Name, ToJson(vec3(0)));
		else if (socket.Sort == GraphSort::Quat)
			node.Values.Set(socket.Name, ToJson(quat(1, 0, 0, 0)));
	for (const GraphChoice& choice : info.Choices)
		node.Values.Set(choice.Name, choice.Names.front());
	if (info.HasCount)
		node.Values.Set("Count", 2);
	if (kind == GraphNodeKind::Blend1D)
		node.Points = {{0, 0}, {1, 0}};
	if (kind == GraphNodeKind::Blend2D)
		node.Points = {{0, 0}, {0, 1}, {1, 0}, {0, -1}, {-1, 0}};
	return node;
}

AnimationGraph::AnimationGraph()
	: Nodes{MakeGraphNode(GraphNodeKind::Output)}
{
	Nodes[0].Id = 1;
}

namespace
{

template <class T>
T* FindIn(std::vector<T>& all, uint32_t id)
{
	const auto found = std::ranges::find(all, id, &T::Id);
	return found == all.end() ? nullptr : &*found;
}

} // namespace

GraphNode* AnimationGraph::Find(uint32_t id)
{
	return FindIn(Nodes, id);
}

GraphState* AnimationGraph::FindState(uint32_t id)
{
	return FindIn(States, id);
}

GraphTransition* AnimationGraph::FindTransition(uint32_t id)
{
	return FindIn(Transitions, id);
}

const GraphParameter* AnimationGraph::FindParameter(std::string_view name) const
{
	const auto found =
		std::ranges::find_if(Parameters, [&](const GraphParameter& each) { return IsSameName(each.Name, name); });
	return found == Parameters.end() ? nullptr : &*found;
}

const GraphNode* AnimationGraph::OutputOf(uint32_t state) const
{
	const auto found = std::ranges::find_if(
		Nodes, [&](const GraphNode& node) { return node.State == state && node.Kind == GraphNodeKind::Output; });
	return found == Nodes.end() ? nullptr : &*found;
}

uint32_t AnimationGraph::FreeId() const
{
	uint32_t highest = 0;
	const auto look = [&](const auto& all)
	{
		for (const auto& one : all)
			highest = std::max(highest, one.Id);
	};
	look(Nodes);
	look(States);
	look(Transitions);
	return highest + 1;
}

namespace
{

// "Walk", or "Walk 2".
std::string FreeName(
	const std::string& wish, const char* between, const std::function<bool(const std::string&)>& isTaken)
{
	std::string name = wish;
	for (int i = 2; isTaken(name); i++)
		name = std::format("{}{}{}", wish, between, i);
	return name;
}

} // namespace

std::string AnimationGraph::FreeStateName(uint32_t machine, const std::string& wish) const
{
	return FreeName(wish, " ",
		[&](const std::string& name)
		{
			return std::ranges::any_of(States,
				[&](const GraphState& state) { return state.Machine == machine && IsSameName(state.Name, name); });
		});
}

std::string AnimationGraph::FreeParameterName(const std::string& wish) const
{
	std::string name;
	for (const char c : wish)
		if (c == '_' || std::isalpha(static_cast<unsigned char>(c)) ||
			(!name.empty() && std::isdigit(static_cast<unsigned char>(c))))
			name += c;
	if (name.empty())
		name = "Parameter";
	return FreeName(name, "", [&](const std::string& each)
		{ return FindParameter(each) || !CheckFormulaName(each) || IsSameName(each, "time"); });
}

const GraphWire* AnimationGraph::WireInto(uint32_t node, std::string_view input) const
{
	const auto found =
		std::ranges::find_if(Wires, [&](const GraphWire& wire) { return wire.To == node && wire.Input == input; });
	return found == Wires.end() ? nullptr : &*found;
}

bool AnimationGraph::Leads(uint32_t from, uint32_t to) const
{
	std::vector<uint32_t> open{from};
	std::set<uint32_t> seen;
	while (!open.empty())
	{
		const uint32_t at = open.back();
		open.pop_back();
		if (at == to)
			return true;
		if (!seen.insert(at).second)
			continue;
		for (const GraphWire& wire : Wires)
			if (wire.From == at)
				open.push_back(wire.To);
	}
	return false;
}

namespace
{

// Everything about a wire but whether it closes a circle.
Result<void> CheckEnds(const AnimationGraph& graph, const GraphWire& wire)
{
	const GraphNode *from = graph.Find(wire.From), *to = graph.Find(wire.To);
	if (!from || !to)
		return Error{std::format("there is no node {}", from ? wire.To : wire.From)};
	const std::string source = std::format("node {}, a {}", from->Id, NameOf(from->Kind)),
					  target = std::format("node {}, a {}", to->Id, NameOf(to->Kind));
	if (!InfoOf(from->Kind).Gives)
		return Error{std::format("nothing comes out of {}", source)};
	if (from->State != to->State)
		return Error{std::format(
			"{}, and {} do not lie together: a wire cannot lead into a state or out of it", source, target)};
	std::vector<std::string> known;
	std::optional<GraphSort> wanted;
	for (const GraphSocket& socket : InputsOf(*to))
	{
		if (socket.HasPin)
			known.push_back(socket.Name);
		if (socket.HasPin && socket.Name == wire.Input)
			wanted = socket.Sort;
	}
	if (known.empty())
		return Error{std::format("no wire can go into {}", target)};
	if (!wanted)
		return Error{std::format("{}, has no input '{}' for a wire.{} It has {}", target, wire.Input,
			Suggest(wire.Input, known), JoinWords(known))};
	const auto called = [](GraphSort sort)
	{
		return sort == GraphSort::Pose   ? "a pose"
			   : sort == GraphSort::Vec3 ? "a Vec3"
			   : sort == GraphSort::Quat ? "a Quat"
										 : "a number";
	};
	const GraphSort gives = *SortOf(graph, *from);
	// What a parameter that is gone was is not known any more. ProblemsOf tells that one.
	const bool isLost = from->Kind == GraphNodeKind::Parameter && !graph.FindParameter(from->Parameter);
	if (!Fits(gives, *wanted) && !(isLost && *wanted != GraphSort::Pose))
		return Error{std::format(
			"{} of {} takes {}, and out of {} comes {}", wire.Input, target, called(*wanted), source, called(gives))};
	return {};
}

Error Circle(const GraphWire& wire)
{
	return Error{std::format("a wire from node {} to node {} would close a circle: {} already leads to {}", wire.From,
		wire.To, wire.To, wire.From)};
}

} // namespace

Result<void> AnimationGraph::Connect(const GraphWire& wire)
{
	if (const Result<void> good = CheckEnds(*this, wire); !good)
		return good;
	if (Leads(wire.To, wire.From))
		return Circle(wire);
	Disconnect(wire.To, wire.Input);
	Wires.push_back(wire);
	return {};
}

bool AnimationGraph::Disconnect(uint32_t to, std::string_view input)
{
	return std::erase_if(Wires, [&](const GraphWire& wire) { return wire.To == to && wire.Input == input; }) > 0;
}

uint32_t AnimationGraph::AddState(uint32_t machine, const std::string& name, vec2 position)
{
	const uint32_t id = FreeId();
	States.push_back({id, machine, name, position});
	GraphNode output = MakeGraphNode(GraphNodeKind::Output);
	output.Id = id + 1;
	output.State = id;
	Nodes.push_back(std::move(output));
	if (GraphNode* node = Find(machine); node && node->First == 0)
		node->First = id;
	return id;
}

void AnimationGraph::Remove(std::span<const uint32_t> ids, bool mend)
{
	std::set<uint32_t> gone;
	for (const uint32_t id : ids)
	{
		const GraphNode* node = Find(id);
		if (!node && !FindState(id) && !FindTransition(id))
			continue;
		if (node && node->Kind == GraphNodeKind::Output)
			continue;
		gone.insert(id);
		if (!node || !mend)
			continue;
		const GraphWire* source = nullptr;
		for (const GraphSocket& socket : InputsOf(*node))
			if (!source && socket.Sort == GraphSort::Pose)
				source = WireInto(id, socket.Name);
		if (source)
		{
			const uint32_t from = source->From;
			for (GraphWire& onward : Wires)
				if (onward.From == id)
					onward.From = from;
		}
	}
	for (size_t before = 0; before != gone.size();) // What is in a machine, and in the states of that.
	{
		before = gone.size();
		for (const GraphState& state : States)
			if (gone.contains(state.Machine))
				gone.insert(state.Id);
		for (const GraphNode& node : Nodes)
			if (gone.contains(node.State))
				gone.insert(node.Id);
	}
	for (const GraphTransition& each : Transitions)
		if (gone.contains(each.Machine) || gone.contains(each.From) || gone.contains(each.To))
			gone.insert(each.Id);
	const auto isGone = [&](const auto& one) { return gone.contains(one.Id); };
	std::erase_if(Wires, [&](const GraphWire& wire) { return gone.contains(wire.From) || gone.contains(wire.To); });
	std::erase_if(Nodes, isGone);
	std::erase_if(States, isGone);
	std::erase_if(Transitions, isGone);
	for (GraphNode& node : Nodes)
		if (gone.contains(node.First))
		{
			const auto other = std::ranges::find(States, node.Id, &GraphState::Machine);
			node.First = other == States.end() ? 0 : other->Id;
		}
}

void AnimationGraph::RemoveInput(uint32_t id, size_t input)
{
	GraphNode* node = Find(id);
	const size_t count = node ? CountPoses(*node) : 0;
	if (input >= count || count < 2)
		return;
	Disconnect(id, std::to_string(input + 1));
	for (size_t i = input + 1; i < count; i++)
		for (GraphWire& wire : Wires)
			if (wire.To == id && wire.Input == std::to_string(i + 1))
				wire.Input = std::to_string(i);
	if (InfoOf(node->Kind).HasPoints)
		node->Points.erase(node->Points.begin() + static_cast<std::ptrdiff_t>(input));
	else
		node->Values.Set("Count", count - 1);
}

void AnimationGraph::RenameParameter(std::string_view name, const std::string& now)
{
	const std::string before(name);
	for (GraphParameter& parameter : Parameters)
		if (IsSameName(parameter.Name, before))
			parameter.Name = now;
	for (GraphNode& node : Nodes)
	{
		if (IsSameName(node.Parameter, before))
			node.Parameter = now;
		node.Code = RenameInFormula(node.Code, before, now);
	}
	for (GraphTransition& each : Transitions)
		each.Condition = RenameInFormula(each.Condition, before, now);
}

// ---------------------------------------------------------------------------------------------------------------------

namespace
{

bool IsPlace(vec2 at)
{
	return std::isfinite(at.x) && std::isfinite(at.y);
}

Result<void> CheckParameters(const AnimationGraph& graph)
{
	for (size_t i = 0; i < graph.Parameters.size(); i++)
	{
		const GraphParameter& each = graph.Parameters[i];
		const auto about = [&](const std::string& message)
		{ return Error{std::format("parameter '{}': {}", each.Name, message)}; };
		if (const Result<void> good = CheckFormulaName(each.Name); !good)
			return about(good.GetError().Message);
		if (IsSameName(each.Name, "time"))
			return about("it cannot be called that: in conditions `time` is how long it has been in the state");
		if (graph.FindParameter(each.Name) != &each)
			return about("there is another one of that name");
		if (!std::isfinite(each.Start) || !std::isfinite(each.Min) || !std::isfinite(each.Max))
			return about("Start, Min and Max have to be numbers");
		if (each.Min > each.Max)
			return about(std::format("Min, {}, is above Max, {}", each.Min, each.Max));
		if (each.Kind == ParameterKind::Vec3 && each.Start != 0)
			return about("Start is one number, and it is a Vec3: that begins with StartVec3, as in [0, 1.6, 2]");
		if (each.Kind == ParameterKind::Quat && each.Start != 0)
			return about("Start is one number, and it is a Quat: that begins with StartQuat, three numbers for the "
						 "degrees around X, Y and Z, as in [0, 90, 0], or four for x, y, z and w");
		if (each.Kind != ParameterKind::Number && each.Start != 0 && each.Start != 1)
			return about("Start has to be 0 or 1: it is on or off");
	}
	return {};
}

Result<void> CheckNode(const AnimationGraph& graph, const GraphNode& node)
{
	const GraphNodeInfo& info = InfoOf(node.Kind);
	const std::string name = NameOf(node.Kind);
	if (node.State != 0 && !graph.FindState(node.State))
		return Error{std::format("it is to belong to the state {}, which there is not", node.State)};
	if (!IsPlace(node.Position) || !IsPlace(node.EntryPosition) || !IsPlace(node.AnyPosition))
		return Error{"its Position is no place"};
	if (!node.Values.IsObject())
		return Error{"Values has to be an object, as in {\"Speed\": 1.5}"};
	for (const Json::Member& value : node.Values.AsObject())
		if (const Result<void> good = CheckGraphValue(node, value.Name, value.Value); !good)
			return good;
	if (node.Clip && node.Kind != GraphNodeKind::Clip)
		return Error{std::format("a {} takes no Clip: that is a node of its own, with a wire from it", name)};
	if (!node.Parameter.empty() && node.Kind != GraphNodeKind::Parameter)
		return Error{std::format("a {} takes no Parameter: that is a node of its own, with a wire from it", name)};
	if (!node.Code.empty() && node.Kind != GraphNodeKind::Expression)
		return Error{std::format("a {} takes no Code: that belongs to an Expression", name)};
	if (!node.Joint.empty() && !info.HasJoint())
		return Error{std::format("a {} takes no Joint: that belongs to a LookAt or a TwoBoneIK", name)};
	if (!node.Points.empty() && !info.HasPoints)
		return Error{std::format("a {} takes no Points", name)};
	if (info.HasPoints && (node.Points.empty() || node.Points.size() > AnimationGraph::s_MostPoints))
		return Error{std::format("it has to have from 1 to {} Points", AnimationGraph::s_MostPoints)};
	if (!std::ranges::all_of(node.Points, IsPlace))
		return Error{"each of its Points has to be two numbers"};
	if (node.First != 0)
	{
		const GraphState* first = graph.FindState(node.First);
		if (node.Kind != GraphNodeKind::StateMachine || !first || first->Machine != node.Id)
			return Error{std::format("First is to be one of its states, and {} is none", node.First)};
	}
	return {};
}

Result<void> CheckStates(const AnimationGraph& graph)
{
	for (const GraphState& state : graph.States)
	{
		const auto about = [&](const std::string& message)
		{ return Error{std::format("state {} '{}': {}", state.Id, state.Name, message)}; };
		const GraphNode* machine = graph.Find(state.Machine);
		if (!machine || machine->Kind != GraphNodeKind::StateMachine)
			return about(std::format("its Machine has to be the Id of a StateMachine, and {} is none", state.Machine));
		if (state.Name.empty())
			return about("it needs a name");
		if (!IsPlace(state.Position))
			return about("its Position is no place");
		for (const GraphState& other : graph.States)
			if (&other != &state && other.Machine == state.Machine && IsSameName(other.Name, state.Name))
				return about("there is another state of that name in the machine");
		// Up to the graph itself: a machine that lies in one of its own states would have no end.
		int depth = 0;
		for (const GraphState* at = &state; at; depth++)
		{
			if (depth >= AnimationGraph::s_Deepest)
				return about(std::format("machines can lie in states of machines {} deep, and never in themselves",
					AnimationGraph::s_Deepest));
			const GraphNode* above = graph.Find(at->Machine);
			at = above ? graph.FindState(above->State) : nullptr;
		}
	}
	for (const GraphTransition& each : graph.Transitions)
	{
		const auto about = [&](const std::string& message)
		{ return Error{std::format("transition {}: {}", each.Id, message)}; };
		const GraphNode* machine = graph.Find(each.Machine);
		if (!machine || machine->Kind != GraphNodeKind::StateMachine)
			return about(std::format("its Machine has to be the Id of a StateMachine, and {} is none", each.Machine));
		const GraphState *from = graph.FindState(each.From), *to = graph.FindState(each.To);
		if (!to || to->Machine != each.Machine)
			return about(std::format("To has to be a state of its machine, and {} is none", each.To));
		if (each.From != 0 && (!from || from->Machine != each.Machine))
			return about(std::format(
				"From has to be a state of its machine, or 0 for whichever it is in, and {} is neither", each.From));
		if (each.From == each.To)
			return about("it leads from a state to itself");
	}
	return {};
}

} // namespace

Result<void> CheckAnimationGraph(const AnimationGraph& graph)
{
	std::set<uint32_t> ids;
	const auto take = [&](uint32_t id, const std::string& what) -> Result<void>
	{
		if (id == 0)
			return Error{std::format("{} has no Id: it has to be a number from 1 on", what)};
		if (!ids.insert(id).second)
			return Error{
				std::format("the Id {} is there twice: nodes, states and transitions need different ones", id)};
		return {};
	};
	if (const Result<void> good = CheckParameters(graph); !good)
		return good;
	for (const GraphNode& node : graph.Nodes)
	{
		if (const Result<void> good = take(node.Id, std::format("a node, {},", NameOf(node.Kind))); !good)
			return good;
		if (const Result<void> good = CheckNode(graph, node); !good)
			return Error{std::format("node {}: {}", node.Id, good.GetError().Message)};
	}
	for (const GraphState& state : graph.States)
		if (const Result<void> good = take(state.Id, std::format("the state '{}'", state.Name)); !good)
			return good;
	for (const GraphTransition& each : graph.Transitions)
		if (const Result<void> good = take(each.Id, "a transition"); !good)
			return good;
	if (const Result<void> good = CheckStates(graph); !good)
		return good;

	const auto countOutputs = [&](uint32_t state)
	{
		return std::ranges::count_if(graph.Nodes,
			[&](const GraphNode& node) { return node.State == state && node.Kind == GraphNodeKind::Output; });
	};
	if (const auto count = countOutputs(0); count != 1)
		return Error{std::format("there has to be exactly one Output, not {}", count)};
	for (const GraphState& state : graph.States)
		if (const auto count = countOutputs(state.Id); count != 1)
			return Error{std::format("the state '{}' has to have exactly one Output, a node with State {}, not {}",
				state.Name, state.Id, count)};

	std::set<std::pair<uint32_t, std::string_view>> taken;
	AnimationGraph tried;
	tried.Nodes = graph.Nodes;
	for (const GraphWire& wire : graph.Wires)
	{
		if (const Result<void> good = CheckEnds(graph, wire); !good)
			return good;
		if (!taken.insert({wire.To, wire.Input}).second)
			return Error{std::format("two wires go into {} of node {}", wire.Input, wire.To)};
		if (tried.Leads(wire.To, wire.From))
			return Circle(wire);
		tried.Wires.push_back(wire);
	}
	return {};
}

std::vector<FormulaName> FormulaNamesOf(const AnimationGraph& graph, bool isCondition)
{
	std::vector<FormulaName> names;
	for (const GraphParameter& each : graph.Parameters)
		names.push_back({each.Name, each.Kind == ParameterKind::Number ? FormulaSort::Number
									: each.Kind == ParameterKind::Vec3 ? FormulaSort::Vec3
									: each.Kind == ParameterKind::Quat ? FormulaSort::Quat
																	   : FormulaSort::Switch});
	if (isCondition)
		names.push_back({"time", FormulaSort::Number});
	return names;
}

std::vector<GraphProblem> ProblemsOf(const AnimationGraph& graph)
{
	std::vector<GraphProblem> all;
	const std::vector<FormulaName> names = FormulaNamesOf(graph, false), withTime = FormulaNamesOf(graph, true);
	for (const GraphNode& node : graph.Nodes)
	{
		const auto say = [&](std::string message) { all.push_back({node.Id, std::move(message)}); };
		const bool isOutput = node.Kind == GraphNodeKind::Output;
		const GraphNode* output = graph.OutputOf(node.State);
		if (!isOutput && !(output && graph.Leads(node.Id, output->Id)))
			continue; // It lies there and does nothing.
		if (isOutput && !graph.WireInto(node.Id, "Pose"))
		{
			if (const GraphState* state = graph.FindState(node.State))
				all.push_back({state->Id, std::format("the state '{}' has nothing to play yet", state->Name)});
			else
				say("nothing goes into the Output yet: the character stands as its skeleton rests");
			continue;
		}
		if (node.Kind == GraphNodeKind::Clip && !node.Clip)
			say("it has no clip yet");
		if (node.Kind == GraphNodeKind::Parameter && !graph.FindParameter(node.Parameter))
			say(node.Parameter.empty() ? std::string("it names no parameter yet")
									   : std::format("there is no parameter '{}'", node.Parameter));
		if (node.Kind == GraphNodeKind::Expression)
			if (const Result<Formula> formula = Formula::Read(node.Code, names); !formula)
				say(formula.GetError().Message);
		if (InfoOf(node.Kind).HasJoint() && node.Joint.empty())
			say(node.Kind == GraphNodeKind::LookAt ? "it has no joint yet, so nothing is turned"
												   : "it has no start bone yet, so nothing is moved");
		else if (node.Kind == GraphNodeKind::LookAt &&
				 std::abs(glm::dot(AxisNamed(ChosenOf(node, 0)), AxisNamed(ChosenOf(node, 1)))) > 0.5f)
			say("its AimAxis and its UpAxis lie along the same line, so nothing says how the joint turns around it: "
				"choose another UpAxis");
		if (node.Kind == GraphNodeKind::StateMachine &&
			std::ranges::find(graph.States, node.Id, &GraphState::Machine) == graph.States.end())
			say("it has no states yet");
		std::vector<std::string> missing;
		for (const GraphSocket& socket : InputsOf(node))
			if (socket.Sort == GraphSort::Pose && !graph.WireInto(node.Id, socket.Name))
				missing.push_back(socket.Name);
		if (!missing.empty())
			say(std::format("nothing goes into {}", JoinWords(missing)));
	}
	for (const GraphTransition& each : graph.Transitions)
	{
		if (each.IsOff || each.Wait != TransitionWait::Condition)
			continue;
		const auto say = [&](std::string message) { all.push_back({each.Id, std::move(message)}); };
		if (each.Condition.find_first_not_of(" \t\r\n") == std::string::npos)
		{
			say("it has no condition yet, so it is never taken");
			continue;
		}
		const Result<Formula> formula = Formula::Read(each.Condition, withTime);
		if (!formula)
			say(formula.GetError().Message);
		else if (formula->Gives() == FormulaSort::Number)
			say("its condition gives a number: compare it with something, as in Speed > 0");
	}
	return all;
}

AnimationGraph AnimationGraphOf(const Animator& animator)
{
	AnimationGraph graph;
	graph.Nodes[0].Position = {360, 0};
	const auto add = [&](GraphNodeKind kind, vec2 position, uint32_t state) -> GraphNode&
	{
		GraphNode node = MakeGraphNode(kind, position);
		node.Id = graph.FreeId();
		node.State = state;
		graph.Nodes.push_back(std::move(node));
		return graph.Nodes.back();
	};
	const auto connect = [&](uint32_t from, uint32_t to, const std::string& input)
	{
		[[maybe_unused]] const Result<void> good = graph.Connect({from, to, input});
		assert(good);
	};
	if (animator.Motions.empty())
		return graph;
	GraphNode& made = add(GraphNodeKind::StateMachine, {80, 0}, 0);
	const uint32_t machine = made.Id;
	made.Label = "Motions";
	connect(machine, 1, "Pose");

	std::vector<uint32_t> states;
	for (const Motion& motion : animator.Motions)
	{
		const auto number = static_cast<float>(states.size());
		const std::string name = motion.Name.empty() ? std::string("Motion") : motion.Name;
		const uint32_t state =
			graph.AddState(machine, graph.FreeStateName(machine, name), {number == 0 ? 0.0f : 300.0f, number * 90});
		states.push_back(state);
		if (motion.Name == animator.Playing && !motion.Name.empty())
			graph.Find(machine)->First = state;
		const uint32_t output = graph.OutputOf(state)->Id;
		graph.Find(output)->Position = {560, 0};
		const auto addClip = [&](const MotionClip& clip, vec2 position)
		{
			GraphNode& node = add(GraphNodeKind::Clip, position, state);
			node.Clip = clip.Clip;
			node.Values.Set("Play", motion.Loops ? "Loop" : "Once");
			node.Values.Set("Speed", std::clamp(motion.Speed, 0.0f, 100.0f));
			return node.Id;
		};
		if (motion.Clips.size() == 1)
			connect(addClip(motion.Clips[0], {260, 0}), output, "Pose");
		else if (motion.Clips.size() > 1)
		{
			std::vector<MotionClip> clips = motion.Clips;
			clips.resize(std::min(clips.size(), AnimationGraph::s_MostPoints));
			std::ranges::stable_sort(clips, {}, &MotionClip::At);
			GraphParameter position{graph.FreeParameterName(name + "Blend"), ParameterKind::Number, motion.Blend};
			position.Min = clips.front().At;
			position.Max = clips.back().At;
			graph.Parameters.push_back(position);
			GraphNode& reads = add(GraphNodeKind::Parameter, {40, -120}, state);
			reads.Parameter = position.Name;
			const uint32_t source = reads.Id, blend = add(GraphNodeKind::Blend1D, {280, 0}, state).Id;
			graph.Find(blend)->Points.clear();
			for (const MotionClip& clip : clips)
				graph.Find(blend)->Points.push_back({clip.At, 0});
			for (size_t i = 0; i < clips.size(); i++)
				connect(addClip(clips[i], {0, float(i) * 150}), blend, std::to_string(i + 1));
			connect(source, blend, "Position");
			connect(blend, output, "Pose");
		}
	}
	for (size_t i = 0; i < states.size(); i++)
	{
		const Motion& motion = animator.Motions[i];
		GraphTransition change;
		change.Machine = machine;
		change.Seconds = std::clamp(animator.FadeSeconds, 0.0f, 60.0f);
		change.To = states[i];
		change.Id = graph.FreeId();
		if (states.size() > 1)
		{
			const GraphParameter trigger{
				graph.FreeParameterName(motion.Name.empty() ? "Motion" : motion.Name), ParameterKind::Trigger};
			graph.Parameters.push_back(trigger);
			change.Condition = trigger.Name;
			graph.Transitions.push_back(change);
		}
		const auto next = std::ranges::find(animator.Motions, motion.Next, &Motion::Name);
		if (motion.Loops || motion.Next.empty() || next == animator.Motions.end() || next->Name == motion.Name)
			continue;
		change.Id = graph.FreeId();
		change.From = states[i];
		change.To = states[static_cast<size_t>(next - animator.Motions.begin())];
		change.Condition.clear();
		change.Wait = TransitionWait::Finished;
		change.When = TransitionMoment::AtTheEnd;
		graph.Transitions.push_back(change);
	}
	assert(CheckAnimationGraph(graph));
	return graph;
}

// ---------------------------------------------------------------------------------------------------------------------

namespace
{

Result<AnimationGraph> LoadGraph(const std::filesystem::path& path)
{
	AnimationGraph graph;
	if (const Result<void> good = LoadContentFile(path, AnimationGraph::s_AssetKind, TypeOf<AnimationGraph>(), &graph);
		!good)
		return good.GetError();
	return graph;
}

class AnimationGraphFile : public AssetFile
{
public:
	explicit AnimationGraphFile(std::filesystem::path path)
		: m_Path(std::move(path))
	{
	}
	Result<std::shared_ptr<const void>> Read(const AssetPart*) override
	{
		Result<AnimationGraph> graph = LoadGraph(m_Path);
		if (!graph)
			return graph.GetError();
		return std::shared_ptr<const void>(std::make_shared<AnimationGraph>(graph.Take()));
	}

private:
	std::filesystem::path m_Path;
};

} // namespace

AssetImporter MakeAnimationGraphImporter()
{
	return {.Kind = AnimationGraph::s_AssetKind,
		.Extensions = {".animationgraph"},
		.Open = [](const AssetSource& source) -> Result<std::unique_ptr<AssetFile>>
		{ return std::unique_ptr<AssetFile>(std::make_unique<AnimationGraphFile>(source.Path)); },
		.Content = &TypeOf<AnimationGraph>(),
		.ReadContent = [](const std::filesystem::path& path, void* content) -> Result<void>
		{
			Result<AnimationGraph> graph = LoadGraph(path);
			if (!graph)
				return graph.GetError();
			*static_cast<AnimationGraph*>(content) = graph.Take();
			return {};
		},
		.WriteContent = [](const std::filesystem::path& path, const void* content)
		{ return SaveContentFile(path, AnimationGraph::s_AssetKind, TypeOf<AnimationGraph>(), content); }};
}

} // namespace Engine
