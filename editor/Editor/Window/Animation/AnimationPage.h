#pragma once
// The panels of the Animation page and what they share, for the window that holds them.
#include "Editor/Window/Animation/GraphPanel.h"
#include "Editor/Window/Animation/StatesPanel.h"
#include "Editor/Window/Animation/TimelinePanel.h"

namespace Engine::Editor::Ui
{

class AnimationPage
{
public:
	explicit AnimationPage(Workspace& workspace)
		: m_Desk(workspace),
		  m_Graph(workspace, m_Desk),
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
	std::unique_ptr<Panel> MakeGraph() { return std::make_unique<GraphPanel>(Parts()); }
	std::unique_ptr<Panel> MakeStates() { return std::make_unique<StatesPanel>(Parts()); }
	void DrawPictures(nvrhi::ICommandList* commands) { m_Pictures.Draw(commands); }
	// Of what is no step of the history: a pose without a key.
	bool CanUndo() const { return m_Timeline->CanUndo(); }
	bool Undo() { return m_Timeline->Undo(); }

private:
	GraphFrame::Parts Parts() { return {m_Workspace, m_Desk, m_Graph, m_Pictures}; }

	AnimationDesk m_Desk;
	GraphDesk m_Graph;
	CharacterPictures m_Pictures;
	Workspace& m_Workspace;
	TimelinePanel* m_Timeline = nullptr;
};

} // namespace Engine::Editor::Ui
