#include "Editor/ShaderGraph/NodeShape.h"

#include "Editor/Nodes/Columns.h"
#include "Engine/ShaderGraph/ShaderNodes.h"

#include <algorithm>
#include <map>

namespace Engine::Editor
{

float NodeShape::YOf(NodeRow::What what, size_t index) const
{
	for (const NodeRow& row : Rows)
		if (row.Is == what && row.Index == index) // The name is at the top, whatever is below it.
			return row.Y + std::min(row.Height, 26.0f) / 2;
	return s_NodeTitleHeight / 2; // It is folded away.
}

NodeShape ShapeOf(const ShaderGraph& graph, const ShaderNode& node)
{
	using enum NodeRow::What;
	const ShaderNodeInfo& info = InfoOf(node.Kind);
	NodeShape shape{.Size = vec2(info.Width, s_NodeTitleHeight), .Rows = {}};
	if (node.IsFolded)
		return shape;
	float y = s_NodeTitleHeight + 5;
	const auto add = [&](NodeRow::What what, size_t index, float height, bool hasWire = false)
	{
		shape.Rows.push_back({what, index, y, height, hasWire});
		y += height;
	};
	const auto addGroup = [&](size_t group) // 0: what is always there.
	{
		for (size_t i = 0; i < info.Choices.size(); i++)
			if (info.Choices[i].Group == group)
				add(Choice, i, 28);
		if (group == 0)
		{
			if (info.HasImage)
				add(Image, 0, 28 + 116);
			if (info.HasStops)
				add(Ramp, 0, 76);
			if (info.HasCode)
				add(Code, 0, 84);
			for (size_t i = 0; i < info.Switches.size(); i++)
				add(Switch, i, 25);
		}
		for (size_t i = 0; i < info.Inputs.size(); i++)
		{
			const ShaderSocket& input = info.Inputs[i];
			if (input.Group != group || !UsesInput(node, i))
				continue;
			const bool hasWire = graph.WireInto(node.Id, input.Name) != nullptr;
			const bool isNameOnly = hasWire || input.Field == ShaderSocket::FieldLook::None;
			add(Input, i,
				isNameOnly                                       ? s_NodeRowHeight
				: input.Field == ShaderSocket::FieldLook::Vector ? 50.0f
																 : 27.0f,
				hasWire);
		}
	};
	for (size_t i = 0; i < info.Outputs.size(); i++)
		add(Output, i, s_NodeRowHeight);
	addGroup(0);
	for (size_t i = 0; i < info.Groups.size(); i++)
	{
		add(Group, i, 25);
		if (std::ranges::find(node.OpenGroups, info.Groups[i]) != node.OpenGroups.end())
			addGroup(i + 1);
	}
	if (node.HasPicture)
		add(Picture, 0, info.Width - 8);
	shape.Size.y = y + 6;
	return shape;
}

void ArrangeNodes(ShaderGraph& graph, std::span<const uint32_t> ids)
{
	std::map<uint32_t, NodeShape> shapes;
	std::vector<ColumnNode> nodes;
	for (const ShaderNode& node : graph.Nodes)
		if (ids.empty() || std::ranges::find(ids, node.Id) != ids.end())
		{
			const NodeShape& shape = shapes[node.Id] = ShapeOf(graph, node);
			nodes.push_back({node.Id, shape.Size, node.Position, node.Kind == ShaderNodeKind::Output});
		}
	std::vector<ColumnWire> wires;
	for (const ShaderWire& wire : graph.Wires)
		if (shapes.contains(wire.From) && shapes.contains(wire.To))
			wires.push_back({wire.From, wire.To,
				shapes[wire.From].YOfOutput(*InfoOf(graph.Find(wire.From)->Kind).FindOutput(wire.Output)),
				shapes[wire.To].YOfInput(*InfoOf(graph.Find(wire.To)->Kind).FindInput(wire.Input))});
	ArrangeInColumns(nodes, wires);
	for (const ColumnNode& node : nodes)
		graph.Find(node.Id)->Position = node.Position;
}

} // namespace Engine::Editor
