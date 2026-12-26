#pragma once
// The buttons at the left end of the status bar: what lies below the viewport is the General page with the Content
// Browser, the Shader Editor, the Animation page or the Interface page. All of them lie in the same dock, so that it
// stays as high as the user made it, and the panels of the pages that are not shown are left out. What somebody has put
// elsewhere is no part of this and stays.
#include "Editor/Window/Workspace.h"

namespace Engine::Editor::Ui
{

class Pages
{
public:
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
	void ShareOneDock(); // In a layout from when each page had one of its own, with its own height.
	void MakePlaces();   // For panels that a layout does not know yet, because it is older than they are.

	Workspace& m_Workspace;
	std::array<std::optional<PanelId>, static_cast<size_t>(WindowPage::Count)>
		m_InFront; // Of each page, when it was left.
	std::vector<PanelId> m_Returned;
	bool m_IsDockShared = false;
	std::optional<WindowPage> m_HeldOver; // Something that is dragged is held over its button,
	float m_HeldFor = 0;                  // for so many seconds.
};

} // namespace Engine::Editor::Ui
