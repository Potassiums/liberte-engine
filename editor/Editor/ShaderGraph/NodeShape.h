#pragma once
// How large nodes are on the canvas and where their sockets sit, in points: for the canvas that draws them, and to put
// them in order without one.
#include "Engine/ShaderGraph/ShaderGraph.h"

#include <span>

namespace Engine::Editor
{

inline constexpr float s_NodeTitleHeight = 26;
inline constexpr float s_NodeRowHeight = 23; // Of one that holds only a name.

struct NodeRow
{
	enum class What : uint8_t
	{
		Output,
		Choice,
		Switch,
		Image,
		Ramp,
		Code,
		Input,
		Group,
		Picture,
	};
	What Is = What::Output;
	size_t Index = 0;
	float Y = 0, Height = 0; // From the node's top.
	bool HasWire = false;    // Of an input.
};

struct NodeShape
{
	vec2 Size{0.0f};
	std::vector<NodeRow> Rows;
	float YOfOutput(size_t index) const { return YOf(NodeRow::What::Output, index); }
	float YOfInput(size_t index) const { return YOf(NodeRow::What::Input, index); }

private:
	float YOf(NodeRow::What what, size_t index) const;
};
NodeShape ShapeOf(const ShaderGraph& graph, const ShaderNode& node);

// Puts them into columns that lead to the Output from the left, with wires as level as they can be. `ids` empty: all.
// The Output stays where it is, or else the last of them.
void ArrangeNodes(ShaderGraph& graph, std::span<const uint32_t> ids = {});

} // namespace Engine::Editor
