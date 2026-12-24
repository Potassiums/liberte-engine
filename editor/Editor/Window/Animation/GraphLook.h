#pragma once
// The colours of an Animation Graph, and what its nodes, states and numbers look like in words.
#include "Editor/Window/Icons.h"
#include "Editor/Window/Theme.h"
#include "Engine/Animation/GraphNodes.h"

namespace Engine::Editor::Ui
{

inline constexpr ImU32 s_GraphPlate = IM_COL32(56, 59, 63, 255); // Behind the name of a node: all have the same.

ImU32 ColorOf(GraphSort sort);
Icon IconOf(GraphNodeKind kind);
Icon IconOf(GraphFamily family);
std::string PercentText(float share); // "40 %"

} // namespace Engine::Editor::Ui
