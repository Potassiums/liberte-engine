#include "Editor/Window/EditorWindow.h"

#include "Editor/Desktop.h"
#include "Editor/Window/Start/Fulfil.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Product.h"

#include <GLFW/glfw3.h>
#include <imgui_impl_glfw.h>
#include <imgui_internal.h>

#ifdef _WIN32
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#endif

#include <algorithm>
#include <cmath>

namespace Engine::Editor::Ui
{

namespace
{

// After the last thing that happened: names fade, hints appear, and the sky takes a few pictures to come to rest.
constexpr double s_DrawOn = 1.0;
// What nobody announces is seen after this long: a line in the log, a file that another program changed.
constexpr double s_DrawAnyway = 0.5;
constexpr double s_LongestWait = 1.0 / 60; // For the user. Others who ask something wait as long at most.
constexpr double s_SaveEvery = 10;
constexpr float s_LongestPicture = 0.1f; // Seconds. Without this, flying would begin with a jump after a rest.

EditorWindow* WindowOf(GLFWwindow*)
{
	return static_cast<EditorWindow*>(ImGui::GetIO().UserData);
}

void* SystemWindow([[maybe_unused]] GLFWwindow* window)
{
#ifdef _WIN32
	return glfwGetWin32Window(window);
#else
	return nullptr;
#endif
}

} // namespace

EditorWindow::EditorWindow(Session& session, std::unique_ptr<Window> window)
	: m_Session(session),
	  m_Window(std::move(window)),
	  m_Shell(session)
{
}

Result<std::unique_ptr<EditorWindow>> EditorWindow::Open(Session& session, bool isVisible)
{
	if (const Result<void> allowed = AllowWindows(session); !allowed)
		return allowed.GetError();
	// It is shown when it has its place and something to show.
	Result<std::unique_ptr<Window>> window =
		Window::Create({.Title = ProductName, .Width = 1280, .Height = 720, .Visible = false});
	if (!window)
		return window.GetError();
	std::unique_ptr<EditorWindow> editor(new EditorWindow(session, window.Take()));
	if (const Result<void> prepared = editor->Prepare(); !prepared)
		return prepared.GetError();
	editor->m_IsVisible = isVisible;
	return editor;
}

Result<void> EditorWindow::Prepare()
{
	const Result<GraphicsDevice*> card = m_Session.Card();
	if (!card)
		return card.GetError();
	Result<std::unique_ptr<WindowPainter>> painter = WindowPainter::Create(**card, *m_Window);
	if (!painter)
		return painter.GetError();
	m_Painter = painter.Take();

	GLFWwindow* window = Native();
	m_Interface.MakeCurrent();
	ImGui::GetIO().UserData = this;
	m_PointerMoved = glfwSetCursorPosCallback(window, nullptr);
	glfwSetCursorPosCallback(window, m_PointerMoved);
	ImGui_ImplGlfw_InitForOther(window, true);
	// A pointer that is held moves without end, but to the interface it stays where it was.
	m_PointerMovedOverInterface = glfwSetCursorPosCallback(window,
		[](GLFWwindow* native, double x, double y)
		{
			const EditorWindow& self = *WindowOf(native);
			(self.m_IsPointerHeld ? self.m_PointerMoved : self.m_PointerMovedOverInterface)(native, x, y);
		});
	// While the user resizes the window the system calls this instead of coming back to Run.
	glfwSetWindowRefreshCallback(window,
		[](GLFWwindow* native)
		{
			WindowOf(native)->m_IsStirred = true;
			WindowOf(native)->Round();
		});
	glfwSetDropCallback(window,
		[](GLFWwindow* native, int count, const char** paths)
		{
			EditorWindow& self = *WindowOf(native);
			for (int i = 0; i < count; i++)
				self.m_Shell.Shared().DroppedFiles.push_back(PathFromUtf8(paths[i]));
			self.m_IsStirred = true;
		});

	Workspace& shared = m_Shell.Shared();
	m_Title = TitleRow::Put(window, shared.Frame,
		[this]
		{
			m_IsStirred = true;
			Round();
		});
	shared.Frame.HasOwnTitle = m_Title != nullptr;
	if (HasFileQuestions())
	{
		shared.Dialogs.AskForFolder = [window](const std::string& title)
		{ return Editor::AskForFolder(SystemWindow(window), title); };
		shared.Dialogs.AskForFiles = [window](const std::string& title)
		{ return Editor::AskForFiles(SystemWindow(window), title); };
	}
	const auto check = [&shared](const Result<void>& done)
	{
		if (!done)
			shared.Say(done.GetError().Describe(), LogLevel::Warning);
	};
	shared.Dialogs.Reveal = [check](const std::filesystem::path& path) { check(RevealFile(path)); };
	shared.Dialogs.OpenText = [check, &shared](const std::filesystem::path& file, int line)
	{
		const Preferences& settings = shared.Settings();
		const Result<std::filesystem::path> program = FindTextEditor(settings.ScriptEditor, settings.ScriptProgram);
		check(program ? OpenInTextEditor(*program, file, line, shared.Edited.ProjectFolder()) : program.GetError());
	};
	shared.Dialogs.HasEditor = [](TextEditor which) { return FindTextEditor(which, {}).IsOk(); };
	shared.Dialogs.OpenWith = [check](const std::filesystem::path& file) { check(AskToOpen(file)); };
	return {};
}

EditorWindow::~EditorWindow()
{
	m_Interface.MakeCurrent();
	KeepPicture(m_Session);
	SavePreferences();
	m_Title.reset();
	if (ImGui::GetIO().BackendPlatformUserData)
	{
		glfwSetCursorPosCallback(Native(), m_PointerMovedOverInterface);
		glfwSetWindowRefreshCallback(Native(), nullptr);
		glfwSetDropCallback(Native(), nullptr);
		ImGui_ImplGlfw_Shutdown();
	}
}

void EditorWindow::Run(std::function<bool()> work)
{
	m_Work = std::move(work);
	Round(); // So that there is something in it when it appears.
	if (m_IsVisible)
		ShowAt(Native(), m_Session.UserPreferences().Window);
	while (!HasEnded())
	{
		if (m_HasDrawn)
		{
			m_Painter->WaitForScreen();
			glfwPollEvents();
		}
		else
			glfwWaitEventsTimeout(s_LongestWait);
		Round();
	}
	m_Work = {};
}

void EditorWindow::Round()
{
	// A question of the system's, asked while a picture is made, has the window drawn anew.
	if (m_IsInRound || HasEnded())
		return;
	m_IsInRound = true;
	m_Interface.MakeCurrent();
	TakeInput();
	m_IsStirred |= m_Work && m_Work();
	m_Interface.MakeCurrent(); // Another window may have been drawn or closed meanwhile.
	const double now = glfwGetTime();
	if (std::exchange(m_IsStirred, false))
		m_DrawUntil = now + s_DrawOn;
	m_HasDrawn = false;
	if (now < m_DrawUntil || m_Shell.IsAwake() || now >= m_LastDrawn + std::min(s_DrawAnyway, m_Shell.LongestRest()))
	{
		m_LastDrawn = now;
		Draw();
	}
	if (now >= m_LastSaved + s_SaveEvery)
	{
		m_LastSaved = now;
		SavePreferences();
	}
	m_IsInRound = false;
	FollowWishes(); // Some of them have the window drawn at once.
}

void EditorWindow::TakeInput()
{
	WindowFrame& frame = m_Shell.Shared().Frame;
	const std::vector<InputEvent> events = m_Window->TakeEvents();
	if (m_IsVisible && m_Session.Game())
		m_Session.Game()->SetGamepads(m_Window->Gamepads());
	const ImVec2 dots = ImGui::GetIO().DisplayFramebufferScale;
	const vec2 pixelsPerPoint(std::max(dots.x, 0.1f), std::max(dots.y, 0.1f));
	frame.Motion.reset();
	if (m_IsPointerHeld)
	{
		vec2 motion(0);
		for (const InputEvent& event : events)
			if (event.Control == InputControl::MouseX)
				motion.x += event.Value;
			else if (event.Control == InputControl::MouseY)
				motion.y -= event.Value;
		frame.Motion = motion / pixelsPerPoint;
	}
	m_Shell.SendToGame(events, pixelsPerPoint);

	const bool isActive = glfwGetWindowAttrib(Native(), GLFW_FOCUSED) == GLFW_TRUE,
			   isMaximized = glfwGetWindowAttrib(Native(), GLFW_MAXIMIZED) == GLFW_TRUE;
	m_IsStirred |= !events.empty() || ImGui::GetCurrentContext()->InputEventsQueue.Size > 0 ||
				   isActive != frame.IsActive || isMaximized != frame.IsMaximized;
	// A window that is never shown never becomes the active one, and still has to do all that one does.
	frame.IsActive = isActive || !m_IsVisible;
	frame.IsWatched = isActive && m_IsVisible;
	frame.IsMaximized = isMaximized;
	if (m_Window->ShouldClose())
	{
		glfwSetWindowShouldClose(Native(), GLFW_FALSE); // The interface may have a question first.
		frame.WasAskedToClose = true;
		m_IsStirred = true;
	}
}

void EditorWindow::Draw()
{
	const uvec2 size = m_Window->PixelSize();
	if (size.x == 0 || size.y == 0) // Minimized.
		return;
	ImGui_ImplGlfw_NewFrame();
	ImGuiIO& io = ImGui::GetIO();
	io.DeltaTime = std::min(io.DeltaTime, s_LongestPicture);
	float scale = 1, scaleDown = 1;
	glfwGetWindowContentScale(Native(), &scale, &scaleDown);
	// Where the system counts in units larger than pixels, they are the right size already.
	const float dots = std::max(io.DisplayFramebufferScale.x, 0.1f);
	m_Interface.Begin(std::max(scale / dots, 0.25f) * m_Session.UserPreferences().InterfaceSize);
	m_Shell.Draw();
	m_Interface.End();
	m_HasDrawn =
		m_Painter->Draw(m_Interface.Picture(), [&](nvrhi::ICommandList* commands) { m_Shell.DrawPictures(commands); });
}

void EditorWindow::FollowWishes()
{
	WindowFrame& frame = m_Shell.Shared().Frame;
	if (frame.Title != m_TitleText)
	{
		m_TitleText = frame.Title;
		glfwSetWindowTitle(Native(), m_TitleText.c_str());
	}
	HoldPointer(frame.WantsPointer && glfwGetWindowAttrib(Native(), GLFW_FOCUSED) == GLFW_TRUE);
	if (std::exchange(frame.WantsToMinimize, false))
		glfwIconifyWindow(Native());
	if (std::exchange(frame.WantsToMaximize, false))
		(frame.IsMaximized ? glfwRestoreWindow : glfwMaximizeWindow)(Native());
}

void EditorWindow::HoldPointer(bool isHeld)
{
	if (isHeld == m_IsPointerHeld)
		return;
	m_IsPointerHeld = isHeld;
	m_Window->HoldPointer(isHeld);
}

void EditorWindow::SavePreferences()
{
	m_Shell.KeepLayout();
	if (m_IsVisible && glfwGetWindowAttrib(Native(), GLFW_VISIBLE))
		m_Session.UserPreferences().Window = PlaceOf(Native());
	const Result<void> saved = m_Session.SavePreferences();
	if (!saved && m_CanSave) // Once, not every few seconds.
		Log::Warning("Editor", "The window will not be as it is now the next time. {}", saved.GetError().Describe());
	m_CanSave = saved.IsOk();
}

} // namespace Engine::Editor::Ui
