#include "Editor/ShaderGraph/NodeShape.h"

#include "Engine/ShaderGraph/ShaderNodes.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>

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

namespace
{

struct Arranger
{
	static constexpr float s_BetweenColumns = 64, s_BetweenNodes = 26;

	ShaderGraph& Graph;
	std::vector<uint32_t> Ids;
	std::map<uint32_t, int> Columns; // 0 is the last one.
	std::map<uint32_t, NodeShape> Shapes;

	bool Has(uint32_t id) const { return std::ranges::find(Ids, id) != Ids.end(); }

	// One more than that of the farthest that it leads to. What leads nowhere stands left of the Output, not beside it.
	int ColumnOf(uint32_t id)
	{
		if (const auto known = Columns.find(id); known != Columns.end())
			return known->second;
		const uint32_t output = Graph.Output().Id;
		int column = id != output && Has(output) ? 1 : 0;
		for (const ShaderWire& wire : Graph.Wires)
			if (wire.From == id && Has(wire.To))
				column = std::max(column, ColumnOf(wire.To) + 1);
		return Columns[id] = column;
	}

	// Where its wires would run level, if any lead on.
	std::optional<float> WantedY(uint32_t id)
	{
		const ShaderNodeInfo& info = InfoOf(Graph.Find(id)->Kind);
		float sum = 0;
		int count = 0;
		for (const ShaderWire& wire : Graph.Wires)
		{
			if (wire.From != id || !Has(wire.To))
				continue;
			const ShaderNode& to = *Graph.Find(wire.To);
			sum += to.Position.y + Shapes[wire.To].YOfInput(*InfoOf(to.Kind).FindInput(wire.Input)) -
				   Shapes[id].YOfOutput(*info.FindOutput(wire.Output));
			count++;
		}
		return count ? std::optional(sum / static_cast<float>(count)) : std::nullopt;
	}

	// Each where it wants to be, pushed down by the one above it, and then all of them back up by as much as that was
	// on average. Returns how wide the column is.
	float PlaceColumn(int column, float right)
	{
		struct Place
		{
			ShaderNode* Node;
			std::optional<float> Wanted;
			float Y = 0;
		};
		std::vector<Place> places;
		float width = 0;
		for (const uint32_t id : Ids)
			if (Columns[id] == column)
			{
				places.push_back({Graph.Find(id), WantedY(id)});
				width = std::max(width, Shapes[id].Size.x);
			}
		std::ranges::stable_sort(places, {}, [](const Place& place) { return place.Wanted.value_or(1e6f); });
		std::optional<float> below;
		float pushed = 0;
		int count = 0;
		for (Place& place : places)
		{
			place.Y = std::max(place.Wanted.value_or(below.value_or(0)), below.value_or(-1e9f));
			if (place.Wanted)
			{
				pushed += place.Y - *place.Wanted;
				count++;
			}
			below = place.Y + Shapes[place.Node->Id].Size.y + s_BetweenNodes;
		}
		const float back = count ? pushed / static_cast<float>(count) : 0;
		for (const Place& place : places)
			place.Node->Position = vec2(right - Shapes[place.Node->Id].Size.x, std::round(place.Y - back));
		return width;
	}
};

} // namespace

void ArrangeNodes(ShaderGraph& graph, std::span<const uint32_t> ids)
{
	Arranger arranger{graph, {ids.begin(), ids.end()}, {}, {}};
	if (ids.empty())
		for (const ShaderNode& node : graph.Nodes)
			arranger.Ids.push_back(node.Id);
	int columns = 0;
	for (const uint32_t id : arranger.Ids)
	{
		columns = std::max(columns, arranger.ColumnOf(id) + 1);
		arranger.Shapes[id] = ShapeOf(graph, *graph.Find(id));
	}
	const auto last = std::ranges::find_if(arranger.Ids, [&](uint32_t id) { return arranger.Columns[id] == 0; });
	if (last == arranger.Ids.end())
		return;
	const uint32_t still = *last;
	const vec2 before = graph.Find(still)->Position;
	float right = 0;
	for (int column = 0; column < columns; column++)
		right -= arranger.PlaceColumn(column, right) + Arranger::s_BetweenColumns;
	const vec2 moved = before - graph.Find(still)->Position;
	for (const uint32_t id : arranger.Ids)
		graph.Find(id)->Position += moved;
}

} // namespace Engine::Editor
