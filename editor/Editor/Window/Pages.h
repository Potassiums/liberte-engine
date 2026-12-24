#pragma once
// The buttons at the left end of the status bar: what lies below the viewport is the General page with the Content
// Browser, the Shader Editor, or the Animation page. Each page has a place of its own among the docked panels, so that
// it comes back as it was, and those of the others are left out. What somebody has put elsewhere is no part of this and
// stays.
#include "Editor/Window/Workspace.h"

namespace Engine::Editor::Ui
{

class Pages
{
public:
	static constexpr float ShareOfNodes = 0.5f; // Of the height, for the pages that work on one thing.

	explicit Pages(Workspace& workspace)
		: m_Workspace(workspace)
	{
	}

	// Before the panels are drawn. Goes to where the panel that is wanted lies, and away from a page without any.
	void Update();
	// It is open, but belongs to the page that is not shown.
	bool IsAway(PanelId panel) const;
	void DrawButtons(float& left, float top, float height); // `left`: after them.
	void TurnTo(WindowPage page);
	// Once: which panels have to be brought to the front again, now that they are there.
	std::vector<PanelId> TakeReturned() { return std::exchange(m_Returned, {}); }

private:
	void MakePlaces(); // For panels that a layout does not know yet, because it is older than they are.

	Workspace& m_Workspace;
	std::array<std::optional<PanelId>, 3> m_InFront; // Of each page, when it was left.
	std::vector<PanelId> m_Returned;
};

} // namespace Engine::Editor::Ui
