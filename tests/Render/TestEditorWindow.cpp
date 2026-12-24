// The editor's window as the system has it. It exists here, but is never shown.
#include "Editor/Automation/AutomationServer.h"
#include "Editor/SessionFixture.h"
#include "Editor/Window/EditorWindow.h"
#include "Engine/Core/File.h"
#include "Engine/Render/GraphicsDevice.h"
#include "TemporaryFolder.h"

#include <GLFW/glfw3.h>
#include <doctest/doctest.h>
#include <imgui_internal.h>

#include <chrono>

#ifdef _WIN32
#include "Programs/ChildProcess.h"

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
// clang-format off
#include <windows.h>
#include <dwmapi.h>
// clang-format on
#endif

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct EditorWindowFixture : SessionFixture
{
	EditorWindowFixture()
	{
		Editor->LoadPreferencesFrom(Folder / "Editor.json");
		Result<std::unique_ptr<Ui::EditorWindow>> window = Ui::EditorWindow::Open(*Editor, false);
		REQUIRE_MESSAGE(window.IsOk(), window.GetError().Describe());
		Window = window.Take();
		Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Folder / "Game")}})));
		Rounds();
	}
	~EditorWindowFixture()
	{
		CHECK(Editor->Card().Take()->ErrorCount() == 0);
		if (Window)
			CHECK(glfwGetWindowAttrib(Window->Native(), GLFW_VISIBLE) == GLFW_FALSE);
	}
	void Rounds(int count = 8) const
	{
		for (int i = 0; i < count; i++)
		{
			Engine::Window::PollEvents();
			Window->Round();
		}
	}
	Ui::WindowFrame& Frame() const { return Window->Contents().Shared().Frame; }

	Tests::TemporaryFolder Folder;
	std::unique_ptr<Ui::EditorWindow> Window;
};

} // namespace

TEST_SUITE_BEGIN("EditorWindow");

TEST_CASE_FIXTURE(EditorWindowFixture, "The window goes on until it is closed, and does the program's work besides")
{
	int rounds = 0;
	Window->Run(
		[&]
		{
			Window->Round(); // As when the system has it drawn in the middle of a round.
			if (++rounds == 5)
				glfwSetWindowShouldClose(Window->Native(), GLFW_TRUE);
			return false;
		});
	CHECK(Window->HasEnded());
	CHECK(rounds == 6); // Once more, because it is only seen in the next one.
	CHECK(Frame().Title == "Untitled - Game");
}

TEST_CASE_FIXTURE(EditorWindowFixture, "What is not saved is asked about before the window closes")
{
	Create("Crate");
	glfwSetWindowShouldClose(Window->Native(), GLFW_TRUE);
	Rounds();
	CHECK_FALSE(Window->HasEnded());
	CHECK(ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel));
	// Another program may still have it end.
	Run("Editor.Quit", R"({"DiscardChanges": true})");
	Rounds();
	CHECK(Window->HasEnded());
}

TEST_CASE_FIXTURE(EditorWindowFixture, "Where the panels are is remembered")
{
	const Json place = ToJson(Editor->UserPreferences().Window);
	Editor->UserPreferences().InterfaceSize = 1.25f;
	glfwSetWindowSize(Window->Native(), 900, 700);
	Rounds();
	Window.reset();
	const Preferences kept = LoadPreferences(Folder / "Editor.json");
	CHECK(kept.InterfaceSize == 1.25f);
	CHECK(kept.Layout.find("[Docking]") != std::string::npos);
	CHECK(ToJson(kept.Window) == place); // That of a window which was never shown is nobody's wish.
}

#ifdef _WIN32

namespace
{

struct TitleFixture : EditorWindowFixture
{
	HWND Native() const { return glfwGetWin32Window(Window->Native()); }
	LRESULT WhatIsAt(float x, float y) const
	{
		POINT at{LONG(x), LONG(y)};
		ClientToScreen(Native(), &at);
		return SendMessageW(Native(), WM_NCHITTEST, 0, MAKELPARAM(at.x, at.y));
	}
	static ImVec2 MiddleOf(const ImVec4& place) { return {(place.x + place.z) / 2, (place.y + place.w) / 2}; }
};

} // namespace

TEST_CASE_FIXTURE(TitleFixture, "The first row of the interface is the window's title")
{
	REQUIRE(Frame().HasOwnTitle);
	RECT whole{}, room{};
	GetWindowRect(Native(), &whole);
	GetClientRect(Native(), &room);
	POINT corner{0, 0};
	ClientToScreen(Native(), &corner);
	CHECK(corner.y == whole.top); // The system has put nothing above it.
	REQUIRE(Frame().TitleHeight > 0);

	const float right = float(room.right), low = Frame().TitleHeight * 0.75f;
	REQUIRE(Frame().TitleHoles.size() == 3); // Two of the buttons, and the menus.
	for (const ImVec4& hole : Frame().TitleHoles)
		CHECK(WhatIsAt(MiddleOf(hole).x, low) == HTCLIENT);
	CHECK(WhatIsAt(MiddleOf(Frame().MaximizeButton).x, low) == HTMAXBUTTON);
	CHECK(WhatIsAt(right * 0.7f, low) == HTCAPTION);
	CHECK(WhatIsAt(right * 0.7f, Frame().TitleHeight + 2) == HTCLIENT);
	CHECK(WhatIsAt(right * 0.7f, 1) == HTTOP);
	CHECK(WhatIsAt(1, 1) == HTTOPLEFT);
	CHECK(WhatIsAt(right - 1, 1) == HTTOPRIGHT);
	CHECK(WhatIsAt(float(room.right) / 2, float(room.bottom) + 2) == HTBOTTOM);

	// While a menu is open a click beside it closes that, and does not take the window along.
	Window->Contents().Shared().Actions.Run(Ui::ActionId::ProjectList);
	Rounds();
	CHECK(WhatIsAt(right * 0.7f, low) == HTCLIENT);
}

TEST_CASE_FIXTURE(TitleFixture, "The window is drawn on while the user moves it")
{
	const auto pictures = [&] { return ImGui::GetFrameCount(); };
	const int before = pictures();
	SendMessageW(Native(), WM_ENTERSIZEMOVE, 0, 0);
	const double end = glfwGetTime() + 5;
	while (pictures() < before + 3 && glfwGetTime() < end)
		glfwWaitEventsTimeout(0.05);
	CHECK(pictures() >= before + 3);
	SendMessageW(Native(), WM_EXITSIZEMOVE, 0, 0);
	Engine::Window::PollEvents();
	const int after = pictures();
	Sleep(50);
	Engine::Window::PollEvents();
	CHECK(pictures() == after);
}

TEST_CASE_FIXTURE(TitleFixture, "Another size is drawn at once")
{
	RECT room{};
	GetClientRect(Native(), &room);
	SetWindowPos(Native(), nullptr, 0, 0, 900, 700, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
	Rounds(3);
	GetClientRect(Native(), &room);
	CHECK(ImGui::GetIO().DisplaySize.x == float(room.right));
	CHECK(ImGui::GetIO().DisplaySize.y == float(room.bottom));
	CHECK(room.bottom > 680); // Only the edge below is the system's.
}

TEST_CASE_FIXTURE(TitleFixture, "Keys reach the interface")
{
	const auto press = [&](WPARAM key, LPARAM scan)
	{
		SendMessageW(Native(), WM_KEYDOWN, key, scan << 16 | 1);
		SendMessageW(Native(), WM_KEYUP, key, scan << 16 | 0xC0000001);
		Rounds();
	};
	const Ui::ActionTable& actions = Window->Contents().Shared().Actions;
	CHECK_FALSE(actions.IsOn(Ui::ActionId::Keys));
	press(VK_F1, 0x3B);
	CHECK(actions.IsOn(Ui::ActionId::Keys));
	press(VK_F1, 0x3B);
	CHECK_FALSE(actions.IsOn(Ui::ActionId::Keys));
}

TEST_CASE("The editor as a program has its window, and others use it at the same time")
{
	const Tests::TemporaryFolder folder;
	_wputenv_s(L"ENGINE_USER_FOLDER", (folder / "User").c_str());
	{
		Tests::ChildProcess editor(EDITOR_PROGRAM, {"--hidden"});
		Result<RpcClient> client = Error{"not yet"};
		for (int i = 0; i < 200 && !client; i++)
		{
			Sleep(50);
			client = RunningEditor::Find();
		}
		REQUIRE_MESSAGE(client.IsOk(), client.GetError().Describe());
		const auto call = [&](std::string_view command, const Json& arguments = Json::MakeObject())
		{
			const Result<Json> answer = client->Call(command, arguments);
			REQUIRE_MESSAGE(answer.IsOk(), answer.GetError().Describe());
			return *answer;
		};
		call("Project.Create", Json::MakeObject({{"Folder", PathToUtf8(folder / "Game")}}));
		call("Entity.Create", Json::MakeObject({{"Name", "Crate"}}));
		// The window keeps the game going, as fast as the clock and not as fast as it is asked.
		using Clock = std::chrono::steady_clock;
		const Clock::time_point start = Clock::now();
		call("Play.Start");
		double seconds = 0;
		int64_t steps = 0;
		while (steps < 10 && seconds < 5)
		{
			steps = call("Play.Read").Find("Step")->AsInteger();
			seconds = std::chrono::duration<double>(Clock::now() - start).count();
		}
		CHECK(steps >= 10);
		CHECK(steps <= seconds * 60 + 2);
		call("Play.Stop");
		const Json log = call("Log.Read", Json::MakeObject({{"Level", "Error"}}));
		CHECK_MESSAGE(log.Find("Lines")->AsArray().empty(), WriteJson(log));
		call("Editor.Quit", Json::MakeObject({{"DiscardChanges", true}}));
		CHECK(editor.WaitForEnd() == 0);
	}
	const Preferences kept = LoadPreferences(folder / "User/Editor.json");
	REQUIRE(kept.Projects.size() == 1);
	CHECK(kept.Projects[0].Name == "Game");
	_wputenv_s(L"ENGINE_USER_FOLDER", L"");
}

#endif

TEST_SUITE_END();
