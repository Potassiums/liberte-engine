#pragma once
// One of the places the window is made of. Each is a window of Dear ImGui that can be moved, put beside others or
// closed.
#include "Editor/Window/Workspace.h"

struct ImGuiWindow;

namespace Engine::Editor::Ui
{

struct PanelText
{
	const char* Name;
	Icon Look;
	ActionId Shown;
};
const PanelText& TextOf(PanelId panel);
ImGuiWindow* WindowOf(PanelId panel); // Null: it was never open.
bool IsSeen(PanelId panel);           // Open, and in front in its place.

class Panel
{
public:
	virtual ~Panel() = default;
	// Between Begin and End of its window, whose padding is zero. Only while it can be seen.
	virtual void Draw(Workspace& workspace) = 0;
	// In every picture, also while it is closed or behind another one.
	virtual void Update(Workspace&) {}
};

} // namespace Engine::Editor::Ui
