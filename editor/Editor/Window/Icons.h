#pragma once
// The editor's icons. They are drawn as shapes, so they are sharp at every size and scale.
#include "Editor/Window/IconPaths.h"

#include <imgui.h>

#include <cstdint>
#include <string_view>

namespace Engine::Editor::Ui
{

enum class Icon : uint8_t
{
	None,
#define ENGINE_EDITOR_ICON_NAME(name, path) name,
	ENGINE_EDITOR_ICONS(ENGINE_EDITOR_ICON_NAME)
#undef ENGINE_EDITOR_ICON_NAME
		Count
};

const char* NameOf(Icon icon);
Icon FindIcon(std::string_view name); // None: there is no such one.

// In a square of `size` pixels whose upper left corner is `at`.
void DrawIcon(ImDrawList* list, Icon icon, ImVec2 at, float size, ImU32 color);

struct FolderLook
{
	bool IsOpen = false;
	float Light = 0;        // From 0 to 1: brighter under the mouse.
	Icon Mark = Icon::None; // On its front. Left out where it would be too small to be recognized.
	ImU32 Color = 0;        // 0: grey.
};
void DrawFolder(ImDrawList* list, ImVec2 at, float size, const FolderLook& look = {});

} // namespace Engine::Editor::Ui
