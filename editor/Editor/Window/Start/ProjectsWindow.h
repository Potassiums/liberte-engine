#pragma once
// The projects menu as a window of its own on the desktop, for as long as there is no project to show.
#include "Editor/Window/Interface.h"
#include "Editor/Window/Start/CardShelf.h"
#include "Editor/Window/TitleRow.h"
#include "Editor/Window/WindowPainter.h"

namespace Engine::Editor::Ui
{

class ProjectsWindow
{
public:
	// The session has to outlive it. `isVisible` false: it exists, but is never shown (tests).
	static Result<std::unique_ptr<ProjectsWindow>> Open(Session& session, bool isVisible = true);
	~ProjectsWindow();
	ProjectsWindow(const ProjectsWindow&) = delete;
	ProjectsWindow& operator=(const ProjectsWindow&) = delete;

	// Until something is wanted: a project, or that the program ends (Close). Also ends, with None, when `work` returns
	// false, which is what the program does besides, many times a second. `whenShown`: called once it can be seen.
	ProjectWish Run(const std::function<bool()>& work, const std::function<void()>& whenShown);
	// How far the opening of what was wished for last is. In between it may be called as often as there is something
	// new.
	void ShowOpening(const LoadProgress& progress);
	void Round(); // One picture.
	ProjectsMenu& Contents() { return m_Menu; }
	Interface& Drawn() { return m_Interface; }
	GLFWwindow* Native() const { return m_Window->Native(); }

private:
	ProjectsWindow(Session& session, std::unique_ptr<Window> window);
	Result<void> Prepare(GraphicsDevice& card);

	std::unique_ptr<Window> m_Window;
	WindowFrame m_Frame;
	FileDialogs m_Dialogs;
	Interface m_Interface;
	std::unique_ptr<WindowPainter> m_Painter;
	std::unique_ptr<CardShelf> m_Shelf;
	ProjectsMenu m_Menu;
	std::unique_ptr<TitleRow> m_Title;
	ProjectWish m_Wish, m_Opened;
	double m_OpeningShown = -1;
	bool m_IsVisible = false;
	bool m_IsInRound = false;
};

} // namespace Engine::Editor::Ui
