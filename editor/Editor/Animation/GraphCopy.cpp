#include "Editor/Animation/GraphCopy.h"

#include "Engine/Core/Text.h"
#include "Engine/Reflect/Value.h"

#include <algorithm>
#include <limits>
#include <set>

namespace Engine::Editor
{

bool Uses(const std::string& formula, std::string_view parameter)
{
	return RenameInFormula(formula, parameter, "_") != formula;
}

AnimationGraph TakeParts(const AnimationGraph& graph, std::span<const uint32_t> ids)
{
	std::set<uint32_t> taken;
	for (const uint32_t id : ids)
		if (const GraphNode* node = graph.Find(id); node ? node->Kind != GraphNodeKind::Output : true)
			taken.insert(id);
	for (size_t before = 0; before != taken.size();) // What is in a machine, and in the states of that.
	{
		before = taken.size();
		for (const GraphState& state : graph.States)
			if (taken.contains(state.Machine))
				taken.insert(state.Id);
		for (const GraphNode& node : graph.Nodes)
			if (taken.contains(node.State))
				taken.insert(node.Id);
	}
	AnimationGraph parts;
	parts.Nodes.clear();
	for (const GraphNode& node : graph.Nodes)
		if (taken.contains(node.Id))
			parts.Nodes.push_back(node);
	for (const GraphState& state : graph.States)
		if (taken.contains(state.Id))
			parts.States.push_back(state);
	for (const GraphWire& wire : graph.Wires)
		if (taken.contains(wire.From) && taken.contains(wire.To))
			parts.Wires.push_back(wire);
	for (const GraphTransition& each : graph.Transitions)
		if ((each.From == 0 ? taken.contains(each.Machine) : taken.contains(each.From)) && taken.contains(each.To))
			parts.Transitions.push_back(each);
	for (const GraphParameter& parameter : graph.Parameters)
		if (std::ranges::any_of(parts.Nodes, [&](const GraphNode& node)
				{ return IsSameName(node.Parameter, parameter.Name) || Uses(node.Code, parameter.Name); }) ||
			std::ranges::any_of(
				parts.Transitions, [&](const GraphTransition& each) { return Uses(each.Condition, parameter.Name); }))
			parts.Parameters.push_back(parameter);
	return parts;
}

namespace
{

bool IsOutermost(const AnimationGraph& parts, const GraphNode& node)
{
	return !parts.FindState(node.State);
}

bool IsOutermost(const AnimationGraph& parts, const GraphState& state)
{
	return !parts.Find(state.Machine);
}

} // namespace

bool HasNodes(const AnimationGraph& parts)
{
	return std::ranges::any_of(parts.Nodes, [&](const GraphNode& node) { return IsOutermost(parts, node); });
}

bool HasStates(const AnimationGraph& parts)
{
	return std::ranges::any_of(parts.States, [&](const GraphState& state) { return IsOutermost(parts, state); });
}

vec2 CornerOf(const AnimationGraph& parts)
{
	vec2 corner(std::numeric_limits<float>::max());
	for (const GraphNode& node : parts.Nodes)
		if (IsOutermost(parts, node))
			corner = glm::min(corner, node.Position);
	for (const GraphState& state : parts.States)
		if (IsOutermost(parts, state))
			corner = glm::min(corner, state.Position);
	return corner.x == std::numeric_limits<float>::max() ? vec2(0) : corner;
}

namespace
{

constexpr const char* s_Mark = "AnimationGraphParts";

struct PartLists // As in a graph, but without what is asked of a whole one.
{
	std::vector<GraphNode> Nodes;
	std::vector<GraphWire> Wires;
	std::vector<GraphState> States;
	std::vector<GraphTransition> Transitions;
	std::vector<GraphParameter> Parameters;
};
void Describe(StructBuilder<PartLists>& type)
{
	type.Name("AnimationGraphParts");
	type.Field("Nodes", &PartLists::Nodes);
	type.Field("Wires", &PartLists::Wires);
	type.Field("States", &PartLists::States);
	type.Field("Transitions", &PartLists::Transitions);
	type.Field("Parameters", &PartLists::Parameters);
}

} // namespace

std::string WriteParts(const AnimationGraph& parts)
{
	const PartLists lists{parts.Nodes, parts.Wires, parts.States, parts.Transitions, parts.Parameters};
	return WriteJson(Json::MakeObject({{s_Mark, ToJson(lists)}}));
}

bool HasParts(std::string_view text)
{
	return text.starts_with('{') && text.substr(0, 60).find(s_Mark) != std::string_view::npos;
}

Result<AnimationGraph> ReadParts(std::string_view text)
{
	const Error none{"There is nothing of an Animation Graph in the clipboard"};
	const Result<Json> json = HasParts(text) ? ReadJson(text) : none;
	const Json* parts = json ? json->Find(s_Mark) : nullptr;
	if (!parts)
		return none;
	Result<PartLists> lists = FromJson<PartLists>(*parts, "The clipboard");
	if (!lists)
		return lists.GetError();
	AnimationGraph graph;
	graph.Nodes = std::move(lists->Nodes);
	graph.Wires = std::move(lists->Wires);
	graph.States = std::move(lists->States);
	graph.Transitions = std::move(lists->Transitions);
	graph.Parameters = std::move(lists->Parameters);
	std::set<uint32_t> ids{0};
	bool isGood = true;
	const auto add = [&](uint32_t id) { isGood &= ids.insert(id).second; };
	for (const GraphNode& node : graph.Nodes)
		add(node.Id);
	for (const GraphState& state : graph.States)
		add(state.Id);
	for (const GraphTransition& each : graph.Transitions)
		add(each.Id);
	for (const GraphWire& wire : graph.Wires)
		isGood &= graph.Find(wire.From) && graph.Find(wire.To);
	for (const GraphTransition& each : graph.Transitions)
		isGood &= graph.FindState(each.To) && (each.From == 0 || graph.FindState(each.From));
	if (!isGood)
		return Error{"What is in the clipboard belongs to no graph as a whole"};
	return graph;
}

std::map<uint32_t, uint32_t> PutParts(
	AnimationGraph& graph, const AnimationGraph& parts, uint32_t sheet, uint32_t machine, vec2 by)
{
	std::map<uint32_t, uint32_t> now;
	uint32_t next = graph.FreeId();
	for (const GraphState& state : parts.States)
		now[state.Id] = next++;
	for (const GraphNode& node : parts.Nodes)
		now[node.Id] = next++;
	for (const GraphTransition& each : parts.Transitions)
		now[each.Id] = next++;

	for (GraphState state : parts.States)
	{
		state.Id = now.at(state.Id);
		if (const auto inside = now.find(state.Machine); inside != now.end())
			state.Machine = inside->second;
		else
		{
			state.Machine = machine;
			state.Name = graph.FreeStateName(machine, state.Name);
			state.Position = glm::round(state.Position + by);
			if (GraphNode* node = graph.Find(machine); node && !node->First)
				node->First = state.Id;
		}
		graph.States.push_back(std::move(state));
	}
	for (GraphNode node : parts.Nodes)
	{
		node.Id = now.at(node.Id);
		if (const auto inside = now.find(node.State); inside != now.end())
			node.State = inside->second;
		else
		{
			node.State = sheet;
			node.Position = glm::round(node.Position + by);
		}
		if (const auto first = now.find(node.First); first != now.end())
			node.First = first->second;
		graph.Nodes.push_back(std::move(node));
	}
	for (const GraphWire& wire : parts.Wires)
		graph.Wires.push_back({now.at(wire.From), now.at(wire.To), wire.Input});
	for (GraphTransition each : parts.Transitions)
	{
		each.Id = now.at(each.Id);
		each.From = each.From ? now.at(each.From) : 0;
		each.To = now.at(each.To);
		const auto inside = now.find(each.Machine);
		each.Machine = inside == now.end() ? machine : inside->second;
		graph.Transitions.push_back(std::move(each));
	}
	for (const GraphParameter& parameter : parts.Parameters)
		if (!graph.FindParameter(parameter.Name))
			graph.Parameters.push_back(parameter);
	return now;
}

} // namespace Engine::Editor
