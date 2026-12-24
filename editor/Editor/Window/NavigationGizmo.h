#pragma once
// The six balls at the upper right of the viewport: dragged they turn the view, and a click on one looks from there.
#include "Editor/View/ViewCamera.h"
#include "Editor/Window/Workspace.h"

namespace Engine::Editor::Ui
{

class NavigationGizmo
{
public:
	static constexpr float Radius = 58; // Points, from its middle to its edge.

	// In every picture, before the view is used. `mustStop`: somebody moves the view in another way.
	void Update(Workspace& workspace, bool mustStop);
	void Draw(Workspace& workspace, const quat& eye, ImVec2 middle);

private:
	bool m_IsHeld = false;
	bool m_IsDragged = false;
	ImVec2 m_From;
	bool m_IsGoing = false; // To another side, for a moment.
	float m_Gone = 0;
	vec2 m_Start{0.0f}, m_Goal{0.0f}; // Yaw and pitch.
};

} // namespace Engine::Editor::Ui
