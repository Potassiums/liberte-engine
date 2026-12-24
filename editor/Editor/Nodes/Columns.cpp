#include "Editor/Nodes/Columns.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>

namespace Engine::Editor
{

namespace
{

struct Arranger
{
	static constexpr float s_BetweenColumns = 64, s_BetweenNodes = 26;

	std::span<ColumnNode> Nodes;
	std::span<const ColumnWire> Wires;
	std::map<uint32_t, int> Columns; // 0 is the last one.

	ColumnNode& Find(uint32_t id) const { return *std::ranges::find(Nodes, id, &ColumnNode::Id); }

	// One more than that of the farthest that it leads to. What leads nowhere stands left of the last, not beside it.
	int ColumnOf(const ColumnNode& node)
	{
		if (const auto known = Columns.find(node.Id); known != Columns.end())
			return known->second;
		int column = !node.IsLast && std::ranges::any_of(Nodes, &ColumnNode::IsLast) ? 1 : 0;
		for (const ColumnWire& wire : Wires)
			if (wire.From == node.Id)
				column = std::max(column, ColumnOf(Find(wire.To)) + 1);
		return Columns[node.Id] = column;
	}

	// Where its wires would run level, if any lead on.
	std::optional<float> WantedY(uint32_t id) const
	{
		float sum = 0;
		int count = 0;
		for (const ColumnWire& wire : Wires)
			if (wire.From == id)
			{
				sum += Find(wire.To).Position.y + wire.ToY - wire.FromY;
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
			ColumnNode* Node;
			std::optional<float> Wanted;
			float Y = 0;
		};
		std::vector<Place> places;
		float width = 0;
		for (ColumnNode& node : Nodes)
			if (Columns[node.Id] == column)
			{
				places.push_back({&node, WantedY(node.Id)});
				width = std::max(width, node.Size.x);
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
			below = place.Y + place.Node->Size.y + s_BetweenNodes;
		}
		const float back = count ? pushed / static_cast<float>(count) : 0;
		for (const Place& place : places)
			place.Node->Position = vec2(right - place.Node->Size.x, std::round(place.Y - back));
		return width;
	}
};

} // namespace

void ArrangeInColumns(std::span<ColumnNode> nodes, std::span<const ColumnWire> wires)
{
	Arranger arranger{nodes, wires, {}};
	int columns = 0;
	for (const ColumnNode& node : nodes)
		columns = std::max(columns, arranger.ColumnOf(node) + 1);
	const auto last =
		std::ranges::find_if(nodes, [&](const ColumnNode& node) { return arranger.Columns[node.Id] == 0; });
	if (last == nodes.end())
		return;
	const vec2 before = last->Position;
	float right = 0;
	for (int column = 0; column < columns; column++)
		right -= arranger.PlaceColumn(column, right) + Arranger::s_BetweenColumns;
	const vec2 moved = before - last->Position;
	for (ColumnNode& node : nodes)
		node.Position += moved;
}

} // namespace Engine::Editor
