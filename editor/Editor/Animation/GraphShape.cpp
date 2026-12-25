#include "Editor/Animation/GraphShape.h"

#include "Editor/Nodes/Columns.h"
#include "Engine/Animation/GraphNodes.h"

#include <algorithm>
#include <map>

namespace Engine::Editor
{

static constexpr float s_LineHeight = 26;

float GraphShape::YOfInput(size_t index) const
{
	for (const GraphRow& row : Rows)
		if (row.Is == GraphRow::What::Input && row.Index == index)
			return row.Y + std::min(row.Height, s_LineHeight) / 2; // Where its name is.
	return s_GraphTitleHeight / 2;                                 // It is folded away.
}

GraphShape ShapeOf(const AnimationGraph& graph, const GraphNode& node)
{
	using enum GraphRow::What;
	const GraphNodeInfo& info = InfoOf(node.Kind);
	GraphShape shape{.Size = vec2(info.Width, s_GraphTitleHeight), .Rows = {}};
	if (node.IsFolded)
		return shape;
	float y = s_GraphTitleHeight + 5;
	const auto add = [&](GraphRow::What what, float height, size_t index = 0, bool hasWire = false)
	{
		shape.Rows.push_back({what, index, y, height, hasWire});
		y += height;
	};
	if (node.Kind == GraphNodeKind::Clip)
	{
		add(Clip, 28);
		add(Time, 20);
	}
	if (node.Kind == GraphNodeKind::LookAt)
		add(Joint, 28);
	if (node.Kind == GraphNodeKind::Blend1D)
		add(Track, 46);
	if (node.Kind == GraphNodeKind::Blend2D)
		add(Plane, info.Width - 24);
	if (node.Kind == GraphNodeKind::StateMachine)
		add(State, 30);
	if (node.Kind == GraphNodeKind::Parameter)
		add(Name, 28);
	if (node.Kind == GraphNodeKind::Expression)
	{
		add(Code, 28);
		add(Result, 20);
	}
	const std::vector<GraphSocket> inputs = InputsOf(node);
	const size_t numbered = CountPoses(node);
	for (size_t i = 0; i < inputs.size(); i++)
	{
		const bool hasWire = graph.WireInto(node.Id, inputs[i].Name) != nullptr;
		const bool isTall = inputs[i].Sort == GraphSort::Vec3 && !hasWire; // Its three numbers lie below its name.
		add(Input,
			isTall                                              ? 2 * s_LineHeight - 2
			: i < numbered || inputs[i].Sort != GraphSort::Pose ? s_LineHeight
																: 23.0f,
			i, hasWire);
		if (i + 1 == numbered && numbered < AnimationGraph::s_MostPoints)
			add(More, 24);
	}
	for (size_t i = 0; i < info.Choices.size(); i++)
		add(Choice, 28, i);
	shape.Size.y = y + 6;
	return shape;
}

void ArrangeNodes(AnimationGraph& graph, uint32_t state, std::span<const uint32_t> ids)
{
	std::map<uint32_t, GraphShape> shapes;
	std::vector<ColumnNode> nodes;
	for (const GraphNode& node : graph.Nodes)
		if (node.State == state && (ids.empty() || std::ranges::find(ids, node.Id) != ids.end()))
		{
			const GraphShape& shape = shapes[node.Id] = ShapeOf(graph, node);
			nodes.push_back({node.Id, shape.Size, node.Position, node.Kind == GraphNodeKind::Output});
		}
	std::vector<ColumnWire> wires;
	for (const GraphWire& wire : graph.Wires)
		if (shapes.contains(wire.From) && shapes.contains(wire.To))
		{
			const std::vector<GraphSocket> inputs = InputsOf(*graph.Find(wire.To));
			const auto input = std::ranges::find(inputs, wire.Input, &GraphSocket::Name) - inputs.begin();
			wires.push_back(
				{wire.From, wire.To, GraphShape::YOfOutput(), shapes[wire.To].YOfInput(static_cast<size_t>(input))});
		}
	ArrangeInColumns(nodes, wires);
	for (const ColumnNode& node : nodes)
		graph.Find(node.Id)->Position = node.Position;
}

void ArrangeStates(AnimationGraph& graph, uint32_t machine)
{
	constexpr float right = 300, down = 104;
	constexpr size_t most = 6; // In one column.
	GraphNode* node = graph.Find(machine);
	const GraphState* first = node ? graph.FindState(node->First) : nullptr;
	if (!first)
		return;
	const vec2 origin = first->Position;
	std::vector<std::vector<uint32_t>> columns{{first->Id}};
	std::vector<uint32_t> open{first->Id};
	const auto isPlaced = [&](uint32_t state) { return std::ranges::find(open, state) != open.end(); };
	const auto place = [&](uint32_t state, size_t column)
	{
		while (column < columns.size() && columns[column].size() >= most)
			column++;
		columns.resize(std::max(columns.size(), column + 1));
		columns[column].push_back(state);
		open.push_back(state);
	};
	for (size_t i = 0; i < open.size(); i++)
	{
		const auto column = std::ranges::find_if(
			columns, [&](const std::vector<uint32_t>& one) { return std::ranges::find(one, open[i]) != one.end(); });
		const auto next = static_cast<size_t>(column - columns.begin()) + 1;
		const uint32_t from = open[i]; // The list grows meanwhile.
		for (const GraphTransition& each : graph.Transitions)
			if (each.Machine == machine && each.From == from && !isPlaced(each.To))
				place(each.To, next);
	}
	for (const GraphState& state : graph.States) // Those that are reached from anywhere, or not at all.
		if (state.Machine == machine && !isPlaced(state.Id))
			place(state.Id, 1);

	for (size_t column = 0; column < columns.size(); column++)
	{
		const auto count = static_cast<float>(columns[column].size());
		for (size_t i = 0; i < columns[column].size(); i++)
			graph.FindState(columns[column][i])->Position =
				origin + vec2(static_cast<float>(column) * right, (static_cast<float>(i) - (count - 1) / 2) * down);
	}
	node->EntryPosition = origin + vec2(s_StateSize.x - right - s_EntrySize.x, (s_StateSize.y - s_EntrySize.y) / 2);
	node->AnyPosition = node->EntryPosition + vec2(0, down);
}

void ArrangeAll(AnimationGraph& graph)
{
	ArrangeNodes(graph, 0);
	for (const GraphState& state : graph.States)
		ArrangeNodes(graph, state.Id);
	for (const GraphNode& node : graph.Nodes)
		if (node.Kind == GraphNodeKind::StateMachine)
			ArrangeStates(graph, node.Id);
}

} // namespace Engine::Editor
