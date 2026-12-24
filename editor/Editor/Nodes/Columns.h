#pragma once
// Puts the nodes of a graph in order: into columns that lead to the last one from the left, with wires as level as they
// can be. Nothing here knows what the nodes are for.
#include "Engine/Math/Math.h"

#include <cstdint>
#include <span>
#include <vector>

namespace Engine::Editor
{

struct ColumnNode
{
	uint32_t Id = 0;
	vec2 Size{0.0f};
	vec2 Position{0.0f};
	bool IsLast = false; // It stands right of all others. At most one is.
};

struct ColumnWire // Between two of them.
{
	uint32_t From = 0, To = 0;
	float FromY = 0, ToY = 0; // Where it leaves the one and comes into the other, from their tops.
};

// Without one that is the last, whichever leads to no other is. That stays where it is.
void ArrangeInColumns(std::span<ColumnNode> nodes, std::span<const ColumnWire> wires);

} // namespace Engine::Editor
