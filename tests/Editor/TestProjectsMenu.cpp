// The projects menu as somebody uses it with a mouse and a keyboard, in front of the editor.
#include "Editor/Window/Start/Fulfil.h"
#include "Editor/WindowFixture.h"
#include "Engine/Core/File.h"
#include "Engine/Game/Project.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <format>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct MenuFixture : WindowFixture
{
	// So many are known, the first of them the one that was open last. None of them is open.
	void Know(int count)
	{
		std::vector<KnownProject>& known = Editor->UserPreferences().Projects;
		known.clear();
		for (int i = 1; i <= count; i++)
		{
			const std::string name = std::format("Game {}", i);
			REQUIRE(SaveProjectFile(Folder / name / s_ProjectFileName, {.Name = name}).IsOk());
			known.push_back({.Folder = PathToUtf8(Folder / name), .Name = name, .Opened = 1000000 - i});
		}
	}
	void Show(bool isForNew = false)
	{
		Window->ShowProjects(isForNew);
		Rest();
	}
	bool IsOpen() const { return Has("projects menu/Open folder") || Has("projects menu/2D scene"); }
	std::string NameOfOpen() const { return Editor->Project() ? Editor->Project()->Name : ""; }
};

} // namespace

TEST_SUITE_BEGIN("Start");

TEST_CASE_FIXTURE(MenuFixture, "A recent project is picked with a click and opened with two")
{
	Know(3);
	Show();
	REQUIRE(IsOpen());
	CHECK(Has("projects menu/Open project")); // The last one is picked already.
	Click("projects menu/Game 3");
	CHECK(IsOpen());
	Click("projects menu/Open project");
	Rest();
	CHECK_FALSE(IsOpen());
	CHECK(NameOfOpen() == "Game 3");
	CHECK(Editor->UserPreferences().Projects.front().Name == "Game 3");
	CHECK(Editor->UserPreferences().Projects.front().Opened > 1700000000); // Now, and not in 1970.

	Show();
	DoubleClick("projects menu/Game 2");
	Rest();
	CHECK_FALSE(IsOpen());
	CHECK(NameOfOpen() == "Game 2");
}

TEST_CASE_FIXTURE(MenuFixture, "The keyboard is enough")
{
	Know(7);
	Show();
	for (int i = 0; i < 5; i++)
		Press(ImGuiKey_RightArrow); // Onto the next page.
	CHECK(Has("projects menu/Game 6"));
	CHECK_FALSE(Has("projects menu/Game 5"));
	Press(ImGuiKey_LeftArrow);
	CHECK(Has("projects menu/Game 5"));
	Press(ImGuiKey_DownArrow);
	CHECK(Has("projects menu/Create project"));
	Press(ImGuiKey_UpArrow);
	CHECK(Has("projects menu/Open project"));
	Press(ImGuiKey_RightArrow);
	Press(ImGuiKey_Enter);
	Rest();
	CHECK(NameOfOpen() == "Game 2");

	Show();
	Press(ImGuiKey_Escape);
	Rest();
	CHECK_FALSE(IsOpen());
	CHECK(NameOfOpen() == "Game 2");
}

TEST_CASE_FIXTURE(MenuFixture, "Five projects are seen at once, and the others on pages")
{
	Know(5);
	Show();
	CHECK_FALSE(Has("projects menu/##later page"));
	Press(ImGuiKey_Escape);
	Know(11);
	Show();
	Click("projects menu/##later page");
	Step();
	CHECK(Has("projects menu/Game 6"));
	Click("projects menu/##later page");
	Click("projects menu/##later page"); // There is none after that.
	Step();
	CHECK(Has("projects menu/Game 11"));
	CHECK_FALSE(Has("projects menu/Game 10"));
	Click("projects menu/##earlier page");
	Step();
	CHECK(Has("projects menu/Game 10"));
}

TEST_CASE_FIXTURE(MenuFixture, "A project whose folder is gone can only be taken off the list")
{
	Know(3);
	std::filesystem::remove_all(Folder / "Game 2");
	Show();
	DoubleClick("projects menu/Game 2");
	Rest();
	REQUIRE(IsOpen());
	CHECK_FALSE(Has("projects menu/Open project"));
	Click("projects menu/Remove from list");
	Step();
	CHECK_FALSE(Has("projects menu/Game 2"));
	CHECK(Editor->UserPreferences().Projects.size() == 2);
	CHECK(Has("projects menu/Open project")); // Another one is picked.
	// Any other goes by its menu, and stays on the disk.
	for (const char* name : {"projects menu/Game 1", "projects menu/Game 3"})
	{
		Click(name, 1);
		Rest();
		Click("Remove from list");
		Rest();
	}
	CHECK(Editor->UserPreferences().Projects.empty());
	CHECK(std::filesystem::exists(Folder / "Game 1/Project.json"));
	CHECK(Has("projects menu/Create project")); // Nothing else is left to do.
}

TEST_CASE_FIXTURE(MenuFixture, "What cannot be opened is said in the menu, which stays")
{
	Know(2);
	REQUIRE(WriteTextFile(Folder / "Game 2/Project.json", "{").IsOk());
	Show();
	DoubleClick("projects menu/Game 2");
	Rest();
	CHECK(IsOpen());
	CHECK_FALSE(Editor->Project());
	Click("projects menu/Game 1");
	Click("projects menu/Open project");
	Rest();
	CHECK(NameOfOpen() == "Game 1");
}

TEST_CASE_FIXTURE(MenuFixture, "Before the window stands still for a project it is said why")
{
	Know(1);
	Show();
	const auto isSaid = [] { return ImGui::GetForegroundDrawList(ImGui::GetMainViewport())->VtxBuffer.Size > 0; };
	Click("projects menu/Game 1");
	CHECK_FALSE(isSaid());
	Button(true); // The second click.
	CHECK(isSaid());
	CHECK_EQ(NameOfOpen(), ""); // It has only been said.
	Button(false);
	CHECK(isSaid());
	Step();
	CHECK_FALSE(isSaid());
	CHECK_EQ(NameOfOpen(), "Game 1");
}

TEST_CASE_FIXTURE(MenuFixture, "A project opens in the scene where one was last")
{
	MakeProject("Tower");
	Create("Crate");
	Run("Scene.Save", R"({"Path": "Levels/Second.scene"})");
	Rest(); // In which the window sees where the user is.
	MakeProject("Other");
	Show();
	DoubleClick("projects menu/Tower");
	Rest();
	CHECK(NameOfOpen() == "Tower");
	CHECK(Editor->NameFile(Editor->ScenePath()) == "Levels/Second.scene");
}

TEST_CASE_FIXTURE(MenuFixture, "What is not saved is asked about before another project is opened")
{
	Know(1);
	MakeProject("Mine");
	Create("Crate");
	Show();
	DoubleClick("projects menu/Game 1");
	Rest();
	CHECK(NameOfOpen() == "Mine");
	REQUIRE(Has("unsaved/Don't Save"));
	Click("unsaved/Don't Save");
	Rest();
	CHECK(NameOfOpen() == "Game 1");
}

TEST_CASE_FIXTURE(MenuFixture, "Folders are chosen in the system's own window")
{
	Know(1);
	std::filesystem::path answer;
	std::vector<std::string> asked;
	Shared().Dialogs.AskForFolder = [&](const std::string& title) -> std::optional<std::filesystem::path>
	{
		asked.push_back(title);
		return answer.empty() ? std::nullopt : std::optional(answer);
	};
	Show();
	Click("projects menu/Open folder"); // And thinks better of it.
	Rest();
	CHECK(asked.size() == 1);
	CHECK(IsOpen());

	answer = Folder / "Elsewhere";
	Click("projects menu/3D play area");
	Click("projects menu/Choose folder");
	Rest();
	CHECK(asked.size() == 2);
	Click("projects menu/Create project");
	Rest();
	CHECK(std::filesystem::equivalent(Editor->ProjectFolder(), Folder / "Elsewhere/My Game"));
	CHECK(Editor->Project()->StartScene == "Scenes/Main.scene");

	answer = Folder / "Game 1";
	Show();
	Click("projects menu/Open folder");
	Rest();
	CHECK(NameOfOpen() == "Game 1");
}

TEST_CASE("The menu fits into a small window")
{
	for (const ImVec2 size : {ImVec2(900, 500), ImVec2(1200, 1000), ImVec2(2400, 1400)})
	{
		CAPTURE(size.x);
		WindowFixture small(false, size, 1.5f);
		small.Window->ShowProjects(true);
		small.Rest();
		for (const char* name :
			{"projects menu/Create project", "projects menu/##close menu", "projects menu/2D scene"})
		{
			const ImRect place = small.Item(name).Place;
			CHECK(ImRect(ImVec2(0, 0), size).Contains(place));
			CHECK(place.GetWidth() > 10);
		}
		small.Click("projects menu/##close menu");
		small.Rest();
		CHECK_FALSE(small.Has("projects menu/2D scene"));
	}
}

TEST_SUITE_END();
