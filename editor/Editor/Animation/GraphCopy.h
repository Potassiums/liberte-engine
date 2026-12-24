#pragma once
// Parts of an Animation Graph with everything that is in them: a machine comes with its states, a state with its nodes.
// That is what is doubled, copied and pasted, also from one graph into another.
#include "Engine/Animation/AnimationGraph.h"

#include <map>
#include <span>

namespace Engine::Editor
{

// Nodes, states and transitions, with the wires and transitions between them and the parameters they speak of. It is no
// whole graph: what lies outermost still belongs to what it was taken from. An Output is not taken by itself.
AnimationGraph TakeParts(const AnimationGraph& graph, std::span<const uint32_t> ids);
bool HasNodes(const AnimationGraph& parts); // Some that lie outermost, and not only states.
bool HasStates(const AnimationGraph& parts);

// Puts them in with Ids that nothing there has: nodes among those of `sheet` (a state, or 0), states into `machine`.
// The outermost ones are moved by `by`. Returns what became of each Id.
std::map<uint32_t, uint32_t> PutParts(
	AnimationGraph& graph, const AnimationGraph& parts, uint32_t sheet, uint32_t machine, vec2 by);
// Where the outermost of them begin.
vec2 CornerOf(const AnimationGraph& parts);

// Whether a formula speaks of the parameter.
bool Uses(const std::string& formula, std::string_view parameter);

// Of parts, for the clipboard; and what is read there makes sense in itself.
std::string WriteParts(const AnimationGraph& parts);
bool HasParts(std::string_view text); // At a glance.
Result<AnimationGraph> ReadParts(std::string_view text);

} // namespace Engine::Editor
