#pragma once
// One of the places the window is made of. Each is a window of Dear ImGui that can be moved, put beside others or
// closed.
#include "Editor/Window/Workspace.h"

namespace Engine::Editor::Ui
{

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
