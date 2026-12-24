#pragma once
// The panels of the Animation page and what they share, for the window that holds them.
#include "Editor/Window/Animation/TimelinePanel.h"

namespace Engine::Editor::Ui
{

class AnimationPage
{
public:
	explicit AnimationPage(Workspace& workspace)
		: m_Desk(workspace),
		  m_Pictures(workspace),
		  m_Workspace(workspace)
	{
	}
	std::unique_ptr<Panel> MakeTimeline()
	{
		auto timeline = std::make_unique<TimelinePanel>(m_Workspace, m_Desk, m_Pictures);
		m_Timeline = timeline.get();
		return timeline;
	}
	void DrawPictures(nvrhi::ICommandList* commands) { m_Pictures.Draw(commands); }
	// Of what is no step of the history: a pose without a key.
	bool CanUndo() const { return m_Timeline->CanUndo(); }
	bool Undo() { return m_Timeline->Undo(); }

private:
	AnimationDesk m_Desk;
	CharacterPictures m_Pictures;
	Workspace& m_Workspace;
	TimelinePanel* m_Timeline = nullptr;
};

} // namespace Engine::Editor::Ui
