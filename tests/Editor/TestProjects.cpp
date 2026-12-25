#include "Editor/SessionFixture.h"
#include "Engine/Core/File.h"
#include "TemporaryFolder.h"

#include <optional>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct ProjectFixture : SessionFixture
{
	ProjectFixture()
		: Folder(std::filesystem::weakly_canonical(Temporary / "My Game"))
	{
	}
	std::string FolderArgument() const { return WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Folder)}})); }
	Json Settings() { return *Run("Project.Read").Find("Settings"); }

	Tests::TemporaryFolder Temporary;
	std::filesystem::path Folder;
};

} // namespace

TEST_SUITE_BEGIN("Projects");

TEST_CASE_FIXTURE(ProjectFixture, "A project is made, saved and opened again with its start scene")
{
	CHECK_EQ(FailureOf("Project.Read"), "no project is open. Project.Open opens one, Project.Create makes a new one");
	CHECK_EQ(Run("Project.Create", FolderArgument()).Find("Folder")->AsString(), PathToUtf8(Folder));
	CHECK_EQ(Settings().Find("Name")->AsString(), "My Game");
	Create("Tree");
	CHECK_EQ(Run("Scene.Save", R"({"Path": "Scenes/Main.scene"})").Find("Path")->AsString(), "Scenes/Main.scene");
	CHECK(std::filesystem::exists(Folder / "Scenes/Main.scene"));
	Run("Project.Set", R"({"Values": {"StartScene": "Scenes/Main.scene", "StepsPerSecond": 30}})");
	CHECK(*Run("Project.Read").Find("IsModified") == Json(true));
	Run("Project.Save");
	CHECK(*Run("Project.Read").Find("IsModified") == Json(false));

	SessionFixture other;
	const Json opened = other.Run("Project.Open", FolderArgument());
	CHECK_EQ(opened.Find("Name")->AsString(), "My Game");
	CHECK_EQ(opened.Find("Scene")->AsString(), "Scenes/Main.scene");
	CHECK(opened.Find("Problems")->AsArray().empty());
	CHECK_EQ(other.Tree(), "Tree");
	CHECK_EQ(other.Editor->Project()->StepsPerSecond, 30);
	// The file itself can be named as well.
	other.Run("Project.Open", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Folder / "Project.json")}})));

	CHECK(FailureOf("Project.Create", FolderArgument()).ends_with("there is a project already. Project.Open opens it"));
}

TEST_CASE_FIXTURE(ProjectFixture, "A setting is changed, undone and redone like everything else")
{
	CHECK_EQ(FailureOf("Project.Set", R"({"Values": {"Name": "A"}})"),
		"no project is open. Project.Open opens one, Project.Create makes a new one");
	Run("Project.Create", FolderArgument());
	const Json before = Settings();
	Run("Project.Set", R"({"Values": {"Input.Actions": [{"Name": "Jump", "Bindings": [{"Control": "Space"}]}]}})");
	Create("Tree");
	Run("Project.Set", R"({"Values": {"Input.Actions[0].DeadZone": 0.5}})");
	const Json after = Settings();
	CHECK_EQ(after.Find("Input")->Find("Actions")->AsArray()[0].Find("DeadZone")->AsReal(), 0.5);

	CHECK_EQ(Run("Edit.Undo").Find("Label")->AsString(), "Change project settings");
	Run("Edit.Undo");
	Run("Edit.Undo");
	CHECK_EQ(Settings(), before);
	for (int i = 0; i < 3; i++)
		Run("Edit.Redo");
	CHECK_EQ(Settings(), after);
	CHECK_EQ(Tree(), "Tree");

	CHECK_EQ(FailureOf("Project.Set", R"({"Values": {"StepsPerSecond": 0}})"),
		"Project.StepsPerSecond has to be a whole number from 1 to 1000, not the number 0");
	CHECK_EQ(FailureOf("Project.Set", R"({"Values": {"Name": ""}})"), "Project: Name must not be empty");
	CHECK_EQ(FailureOf("Project.Set",
				 R"({"Values": {"Input.Actions": [{"Name": "A"}, {"Name": "B"}], "Input.Actions[1].Name": "A"}})"),
		"Project.Input: there are two actions called 'A'");
	CHECK_EQ(Settings(), after);
}

TEST_CASE_FIXTURE(ProjectFixture, "The project's changes and the scene's are told apart")
{
	Run("Project.Create", FolderArgument());
	Run("Project.Set", R"({"Values": {"StepsPerSecond": 30}})");
	CHECK_FALSE(Editor->IsModified());
	CHECK(Editor->IsProjectModified());
	const std::string open = "Project.Open";
	CHECK_EQ(FailureOf(open, FolderArgument()),
		"the project's settings have unsaved changes. Save them with Project.Save, or give Project.Open "
		"DiscardChanges: true");
	CHECK_EQ(FailureOf("Editor.Quit"),
		"the project's settings have unsaved changes. Save them with Project.Save, or give Editor.Quit "
		"DiscardChanges: true");
	Run("Edit.Undo");
	CHECK_FALSE(Editor->IsProjectModified());

	Run("Edit.BeginGroup", R"({"Label": "Both"})");
	Run("Project.Set", R"({"Values": {"StepsPerSecond": 30}})");
	CHECK_FALSE(Editor->IsModified());
	Create("Tree");
	CHECK(Editor->IsModified());
	Run("Edit.EndGroup");
	Run("Edit.Undo");
	CHECK_FALSE(Editor->IsModified());
	CHECK_FALSE(Editor->IsProjectModified());
	Run("Edit.Redo");
	Run("Project.Save");
	CHECK(FailureOf("Editor.Quit").starts_with("the scene has unsaved changes"));
	CHECK_FALSE(Editor->WantsToQuit());
	Run("Editor.Quit", R"({"DiscardChanges": true})");
	CHECK(Editor->WantsToQuit());
}

TEST_CASE_FIXTURE(ProjectFixture, "Files are written inside the project, and none is replaced by accident")
{
	Run("Project.Create", FolderArgument());
	const std::string inside = "has to be something inside " + PathToUtf8(Folder);
	CHECK_EQ(FailureOf("Scene.Save", R"({"Path": "../Main.scene"})"), "../Main.scene: " + inside);
	CHECK_EQ(FailureOf("Scene.Open", R"({"Path": "../Main.scene"})"), "../Main.scene: " + inside);
	CHECK_EQ(FailureOf("Scene.Save", R"({"Path": "Project.json", "Overwrite": true})"),
		"Project.json: the name of a scene's file has to end in .scene, that of a prefab's in .prefab");
	Run("Scene.Save", R"({"Path": "A.scene"})");
	Run("Scene.Save", R"({"Path": "B.scene"})");
	Run("Scene.Save", R"({"Path": "B.scene"})"); // The one that is open.
	CHECK_EQ(FailureOf("Scene.Save", R"({"Path": "A.scene"})"),
		"A.scene: is there already and is not the scene that is open. Overwrite: true replaces it");
	Run("Scene.Save", R"({"Path": "A.scene", "Overwrite": true})");
}

TEST_CASE_FIXTURE(ProjectFixture, "A project opens although its start scene does not")
{
	Run("Project.Create", FolderArgument());
	Run("Project.Set", R"({"Values": {"StartScene": "Gone.scene"}})");
	Run("Project.Save");
	const Json opened = Run("Project.Open", FolderArgument());
	REQUIRE_EQ(opened.Find("Problems")->AsArray().size(), 1);
	const Json& problem = opened.Find("Problems")->AsArray()[0];
	CHECK_EQ(problem.Find("Message")->AsString(), "cannot be opened");
	CHECK_EQ(problem.Find("File")->AsString(), PathToUtf8(Folder / "Gone.scene"));
	CHECK(opened.Find("Scene")->IsNull());

	// One that cannot be opened at all leaves the present one open.
	REQUIRE(WriteTextFile(Temporary / "Broken/Project.json", "{").IsOk());
	CHECK(FailureOf("Project.Open", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Temporary / "Broken")}})))
			  .find("Project.json:1:2") != std::string::npos);
	CHECK(FailureOf("Project.Open", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Temporary / "None")}})))
			.ends_with("there is no project: a project's folder contains a Project.json"));
	CHECK_EQ(Editor->Project()->Name, "My Game");
}

TEST_CASE_FIXTURE(ProjectFixture, "The play area can be walked on from the first moment")
{
	const auto arguments =
		WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Folder)}, {"Scene", "PlayArea"}, {"DiscardChanges", true}}));
	Run("Project.Create", arguments);
	CHECK_EQ(Editor->Project()->StartScene, "Scenes/Main.scene");
	CHECK_EQ(Editor->Project()->Name, "My Game");
	CHECK_FALSE(Editor->IsModified());
	// Everything the scene names came with it.
	SessionFixture other;
	const Json opened = other.Run("Project.Open", FolderArgument());
	CHECK_MESSAGE(opened.Find("Problems")->AsArray().empty(), WriteJson(opened));

	Run("Play.Start", R"({"Paused": true})");
	const auto placeOf = [&](std::string_view name)
	{
		const World& world = Editor->Shown();
		std::optional<vec3> place;
		world.Each<Transform>(
			[&](Entity entity, const Transform& transform)
			{
				if (world.NameOf(entity) == name)
					place = transform.Position;
			});
		REQUIRE_MESSAGE(place, "There is no ", std::string(name));
		return *place;
	};
	const std::vector<std::string> names{
		"Player", "On the landing", "At the doorway", "Ball", "Big ball", "Small ball"};
	std::vector<vec3> before;
	for (const std::string& name : names)
		before.push_back(placeOf(name));
	Run("Play.Step", R"({"Frames": 180})");
	for (size_t i = 0; i < names.size(); i++)
	{
		CAPTURE(names[i]);
		CHECK(glm::distance(placeOf(names[i]), before[i]) < 0.05f); // Nothing falls through, nothing rolls away.
	}
	Run("Play.Stop");
}

TEST_CASE_FIXTURE(ProjectFixture, "A starter replaces nothing that is there")
{
	REQUIRE(WriteTextFile(Folder / "Materials/Ball.material", "mine").IsOk());
	const auto arguments = WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Folder)}, {"Scene", "PlayArea"}}));
	CHECK(FailureOf("Project.Create", arguments)
			.ends_with("is there already, so the project cannot begin with a new one"));
	CHECK_EQ(*ReadTextFile(Folder / "Materials/Ball.material"), "mine");
	CHECK_FALSE(std::filesystem::exists(Folder / "Scenes"));
	CHECK_FALSE(std::filesystem::exists(Folder / "Project.json"));
}

TEST_SUITE_END();
