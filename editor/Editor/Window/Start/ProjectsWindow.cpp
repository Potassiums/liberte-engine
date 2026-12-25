#include "Editor/Window/Start/ProjectsWindow.h"

#include "Editor/Desktop.h"
#include "Engine/Core/Product.h"
#include "Engine/Platform/Folders.h"

#include <GLFW/glfw3.h>
#include <imgui_impl_glfw.h>
#include <imgui_internal.h>

#ifdef _WIN32
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#endif

#include <algorithm>

namespace Engine::Editor::Ui
{

namespace
{

constexpr double s_LongestWait = 1.0 / 60;
constexpr double s_DrawOn = 0.3;     // After the last thing that happened.
constexpr double s_DrawAnyway = 0.5; // For what nobody announces.
constexpr double s_MostForPictures = 0.6;
constexpr double s_ShowOpeningEvery = 0.05;

} // namespace

ProjectsWindow::ProjectsWindow(Session& session, std::unique_ptr<Window> window)
	: m_Window(std::move(window)),
	  m_Menu({.Settings = session.UserPreferences(),
		  .Dialogs = m_Dialogs,
		  .Pictures = nullptr,
		  .ProgramPictures = ProgramFolder() / "Resources/Start",
		  .ProjectPictures = session.ProjectPictures()})
{
}

Result<std::unique_ptr<ProjectsWindow>> ProjectsWindow::Open(Session& session, bool isVisible)
{
	if (const Result<void> allowed = AllowWindows(session); !allowed)
		return allowed.GetError();
	const Result<GraphicsDevice*> card = session.Card();
	if (!card)
		return card.GetError();
	Result<std::unique_ptr<Window>> window = Window::Create({.Title = ProductName,
		.Width = uint32_t(s_ProjectsMenuSize.x),
		.Height = uint32_t(s_ProjectsMenuSize.y),
		.Visible = false,
		.Resizable = false});
	if (!window)
		return window.GetError();
	std::unique_ptr<ProjectsWindow> projects(new ProjectsWindow(session, window.Take()));
	projects->m_IsVisible = isVisible;
	if (const Result<void> prepared = projects->Prepare(**card); !prepared)
		return prepared.GetError();
	// On the screen where the editor's window will be.
	PlaceInMiddle(projects->Native(), {s_ProjectsMenuSize.x, s_ProjectsMenuSize.y}, session.UserPreferences().Window);
	projects->m_Menu.Reset();
	return projects;
}

Result<void> ProjectsWindow::Prepare(GraphicsDevice& card)
{
	Result<std::unique_ptr<WindowPainter>> painter = WindowPainter::Create(card, *m_Window);
	if (!painter)
		return painter.GetError();
	m_Painter = painter.Take();
	m_Shelf = std::make_unique<CardShelf>(card.Nvrhi());
	m_Menu.UsePictures(m_Shelf.get());

	GLFWwindow* window = Native();
	m_Interface.MakeCurrent();
	ImGui_ImplGlfw_InitForOther(window, true);
	// While the user moves it the system holds the program up.
	m_Title = TitleRow::Put(window, m_Frame, [this] { Round(); });
	m_Frame.HasOwnTitle = m_Title != nullptr;
	void* system = nullptr;
#ifdef _WIN32
	system = glfwGetWin32Window(window);
#endif
	if (HasFileQuestions())
		m_Dialogs.AskForFolder = [system](const std::string& title) { return Editor::AskForFolder(system, title); };
	m_Dialogs.Reveal = [this](const std::filesystem::path& path)
	{
		if (const Result<void> shown = RevealFile(path); !shown)
			m_Menu.Say(shown.GetError().Describe());
	};
	return {};
}

ProjectsWindow::~ProjectsWindow()
{
	m_Interface.MakeCurrent();
	m_Title.reset();
	if (ImGui::GetIO().BackendPlatformUserData)
		ImGui_ImplGlfw_Shutdown();
}

void ProjectsWindow::Round()
{
	// A question of the system's, asked while a picture is made, has the window drawn anew.
	if (m_IsInRound)
		return;
	m_IsInRound = true;
	m_Interface.MakeCurrent();
	m_Window->TakeEvents(); // Nothing here is a game's.
	m_Frame.IsActive = glfwGetWindowAttrib(Native(), GLFW_FOCUSED) == GLFW_TRUE || !m_IsVisible;
	if (const uvec2 size = m_Window->PixelSize(); size.x > 0 && size.y > 0) // Else it is minimized.
	{
		ImGui_ImplGlfw_NewFrame();
		const ImVec2 room = ImGui::GetIO().DisplaySize;
		m_Interface.Begin(room.x / s_ProjectsMenuSize.x);
		ImGui::SetNextWindowPos({0, 0});
		ImGui::SetNextWindowSize(room);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
		ImGui::Begin("projects menu", nullptr,
			ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
				ImGuiWindowFlags_NoDocking);
		ImGui::PopStyleVar(2);
		const ProjectWish wish = m_Menu.Draw(&m_Frame);
		ImGui::End();
		m_Interface.End();
		m_Painter->Draw(m_Interface.Picture(), [&](nvrhi::ICommandList* commands) { m_Shelf->Upload(commands); });
		if (wish.What == ProjectWish::Kind::Minimize)
			glfwIconifyWindow(Native());
		else if (wish.What != ProjectWish::Kind::None)
			m_Wish = wish;
	}
	m_IsInRound = false;
}

ProjectWish ProjectsWindow::Run(const std::function<bool()>& work, const std::function<void()>& whenShown)
{
	// It appears with its pictures, unless they take long.
	const double begin = glfwGetTime();
	do
		Round();
	while (m_Shelf->IsBusy() && glfwGetTime() < begin + s_MostForPictures);
	Round();
	if (m_IsVisible)
		ShowInFront(Native());
	whenShown();

	double lastDrawn = 0, drawUntil = 0;
	while (m_Wish.What == ProjectWish::Kind::None)
	{
		glfwWaitEventsTimeout(s_LongestWait);
		if (!work())
			return {};
		if (glfwWindowShouldClose(Native()))
			return {.What = ProjectWish::Kind::Close};
		m_Interface.MakeCurrent();
		const double now = glfwGetTime();
		if (ImGui::GetCurrentContext()->InputEventsQueue.Size > 0)
			drawUntil = now + s_DrawOn;
		if (now < drawUntil || m_Menu.IsWaiting() || now >= lastDrawn + s_DrawAnyway)
		{
			lastDrawn = now;
			Round();
		}
	}
	m_Opened = std::exchange(m_Wish, {});
	m_OpeningShown = -1;
	return m_Opened;
}

void ProjectsWindow::ShowOpening(const LoadProgress& progress)
{
	// Opening it is what takes the time, and not telling of it.
	const double now = glfwGetTime();
	if (now < m_OpeningShown + s_ShowOpeningEvery)
		return;
	m_OpeningShown = now;
	m_Menu.ShowOpening(m_Opened, progress);
	Round();
}

} // namespace Engine::Editor::Ui
