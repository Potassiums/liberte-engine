#include "Editor/Preferences.h"
#include "Editor/SessionFixture.h"
#include "Engine/Core/File.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct FileFixture : SessionFixture
{
	FileFixture()
	{
		Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Folder / "Game")}})));
		Editor->SetTrash(
			[this](const std::filesystem::path& path) -> Result<void>
			{
				if (IsTrashFull)
					return Error{"the bin is full", PathToUtf8(path)};
				std::filesystem::create_directories(Folder / "Trash");
				std::filesystem::rename(path, Folder / "Trash" / path.filename());
				return {};
			});
	}
	std::string Make(const char* path)
	{
		return Run("Asset.Create", WriteJson(Json::MakeObject({{"Path", path}}))).Find("Asset")->AsString();
	}
	bool IsThere(const char* path) const { return std::filesystem::exists(Folder / "Game" / path); }
	std::string PathOf(const std::string& asset) const
	{
		const AssetEntry* entry = Editor->Assets().Find(*AssetId::Parse(asset));
		return entry ? entry->Path : "none";
	}

	Tests::TemporaryFolder Folder;
	bool IsTrashFull = false;
};

} // namespace

TEST_SUITE_BEGIN("FileCommands");

TEST_CASE_FIXTURE(FileFixture, "Folders are made and moved, and what is in them keeps its name for the scene")
{
	Run("File.MakeFolder", R"({"Path": "Things/Red"})");
	CHECK(IsThere("Things/Red"));
	CHECK(FailureOf("File.MakeFolder", R"({"Path": "Things/Red"})").find("there already") != std::string::npos);

	const std::string red = Make("Things/Red/Paint.material");
	Run("File.Move", R"({"Path": "Things/Red/Paint.material", "To": "Things/Red/Rust.material"})");
	CHECK(PathOf(red) == "Things/Red/Rust.material");
	Run("File.Move", R"({"Path": "Things", "To": "Old/Things"})");
	CHECK(PathOf(red) == "Old/Things/Red/Rust.material");
	CHECK_FALSE(IsThere("Things"));

	const std::string blue = Make("Blue.material");
	CHECK_FALSE(FailureOf("File.Move", R"({"Path": "Blue.material", "To": "Old/Things/Red/Rust.material"})").empty());
	CHECK_FALSE(FailureOf("File.Move", R"({"Path": "Blue.material", "To": "Blue.txt"})").empty());
	CHECK_FALSE(FailureOf("File.Move", R"({"Path": "Old", "To": "Old/Things/Old"})").empty());
	CHECK_FALSE(FailureOf("File.Move", R"({"Path": "Blue.material", "To": "../Blue.material"})").empty());
	CHECK(PathOf(blue) == "Blue.material");
	CHECK(PathOf(red) == "Old/Things/Red/Rust.material");
}

TEST_CASE_FIXTURE(FileFixture, "The scene that is open and the start scene follow when they are moved")
{
	Run("Scene.Save", R"({"Path": "Levels/First.scene"})");
	Run("Project.Set", R"({"Values": {"StartScene": "Levels/First.scene"}})");
	Run("File.Move", R"({"Path": "Levels", "To": "Scenes"})");
	CHECK(Editor->NameFile(Editor->ScenePath()) == "Scenes/First.scene");
	CHECK(Editor->Project()->StartScene == "Scenes/First.scene");
	Create("Crate");
	Run("Scene.Save");
	CHECK_FALSE(IsThere("Levels"));
	Run("File.Move", R"({"Path": "Scenes/First.scene", "To": "Scenes/Begin.scene"})");
	CHECK(Editor->Project()->StartScene == "Scenes/Begin.scene");
	Run("Scene.Save");
	CHECK_FALSE(IsThere("Scenes/First.scene"));
}

TEST_CASE_FIXTURE(FileFixture, "Steps that only changed a file are passed over once it is deleted")
{
	const std::string red = Make("Red.material");
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Roughness": 0.25}})", {red}));
	const std::string crate = Create("Crate");
	Run("File.Delete", R"({"Paths": ["Red.material"]})");
	Run("Edit.Undo");
	Run("Edit.Undo");
	CHECK(Editor->Scene().Count() == 0);
	Run("Edit.Redo");
	Run("Edit.Redo");
	CHECK(Editor->Scene().Find(*EntityId::Parse(crate)) != Entity::None);
}

TEST_CASE_FIXTURE(FileFixture, "A copy is an asset of its own")
{
	const std::string red = Make("Red.material");
	Run("File.Copy", R"({"Path": "Red.material", "To": "Copies/Red.material"})");
	CHECK(PathOf(red) == "Red.material");
	const AssetEntry* copy = Editor->Assets().FindFile("Copies/Red.material");
	REQUIRE(copy);
	CHECK(copy->Id.ToText() != red);
	CHECK_FALSE(FailureOf("File.Copy", R"({"Path": "Red.material", "To": "Copies/Red.material"})").empty());
	CHECK_FALSE(FailureOf("File.Copy", R"({"Path": "Copies", "To": "Copies/Again"})").empty());
	Run("File.Copy", R"({"Path": "Copies", "To": "More"})");
	REQUIRE(Editor->Assets().FindFile("More/Red.material"));
	CHECK(Editor->Assets().FindFile("More/Red.material")->Id != Editor->Assets().FindFile("Copies/Red.material")->Id);
}

TEST_CASE_FIXTURE(FileFixture, "What is deleted can be taken back, and the scene that is open stays")
{
	const std::string red = Make("Things/Red.material");
	Make("Things/Blue.material");
	Run("Scene.Save", R"({"Path": "Levels/First.scene"})");
	CHECK_FALSE(FailureOf("File.Delete", R"({"Paths": ["Things", "Levels"]})").empty());
	CHECK_FALSE(FailureOf("File.Delete", R"({"Paths": ["Project.json"]})").empty());
	CHECK_FALSE(FailureOf("File.Delete", R"({"Paths": ["../Game"]})").empty());
	CHECK(IsThere("Things/Red.material"));

	IsTrashFull = true;
	CHECK(FailureOf("File.Delete", R"({"Paths": ["Things/Red.material"]})").find("full") != std::string::npos);
	CHECK(IsThere("Things/Red.material")); // Nothing is ever deleted for good instead.
	IsTrashFull = false;
	Run("File.Delete", R"({"Paths": ["Things/Red.material", "Things"]})"); // The second takes the first along.
	CHECK_FALSE(IsThere("Things"));
	CHECK(PathOf(red) == "none");
	CHECK(std::filesystem::exists(Folder / "Trash/Red.material"));
	CHECK(std::filesystem::exists(Folder / "Trash/Things/Blue.material"));
}

TEST_CASE("What a user has set is kept, and one setting that is wrong takes no other with it")
{
	Log::SetEcho(false);
	const Tests::TemporaryFolder folder;
	const std::filesystem::path file = folder / "Editor.json";
	Preferences set;
	set.FlightSpeed = 12;
	set.Overlays.Grid = false;
	set.Overlays.CameraPreviewWidth = 0.7f; // The most there is.
	set.Overlays.CameraPreviewShape = 0.5625f;
	set.Window = {.X = -1200, .Y = 40, .Width = 1500, .Height = 900, .IsMaximized = false};
	set.Remember(folder / "A", "First");
	set.Remember(folder / "B", "Second").LastScene = "Scenes/Main.scene";
	set.Remember(folder / "A", "First");
	REQUIRE(SavePreferences(file, set).IsOk());
	Preferences read = LoadPreferences(file);
	CHECK(ToJson(read) == ToJson(set));
	REQUIRE(read.Projects.size() == 2);
	CHECK(read.Projects[0].Name == "First"); // The one that was open last.
	CHECK(read.Projects[1].LastScene == "Scenes/Main.scene");

	REQUIRE(WriteTextFile(file, R"({"FlightSpeed": "fast", "TileSize": 120, "Future": 1})").IsOk());
	read = LoadPreferences(file);
	CHECK(read.FlightSpeed == Preferences().FlightSpeed);
	CHECK(read.TileSize == 120);
	// Nor those that belong together with it: these are from an older editor.
	const char* older = R"({"Interface": {"Side": false, "Outline": false, "Ground": "Light", "Links": false,
		"Snap": false, "GridStep": 16}, "TileSize": 120})";
	REQUIRE(WriteTextFile(file, older).IsOk());
	const uint64_t before = Log::LastNumber();
	read = LoadPreferences(file);
	CHECK(Log::LastNumber() == before); // Nothing that the user has to hear of.
	CHECK_FALSE(read.Interface.Snap);
	CHECK(read.Interface.GridStep == 16);
	CHECK(read.Interface.SnapItems);
	CHECK(read.Interface.SnapCanvas);
	CHECK_FALSE(read.Interface.SnapGrid);
	CHECK(read.TileSize == 120);
	// Nor in the list of projects: of one that a newer editor wrote only that is left out.
	const char* newer = R"({"Projects": [{"Folder": "A", "Name": "First", "Future": [1], "Marks": [{"Folder": "Art",
		"Color": "#c86432", "Later": true}]}, {"Folder": "B", "Name": 5}, {"Folder": "C", "Name": "Third"}]})";
	REQUIRE(WriteTextFile(file, newer).IsOk());
	read = LoadPreferences(file);
	REQUIRE(read.Projects.size() == 2); // One of them was wrong.
	CHECK(read.Projects[0].Name == "First");
	CHECK(read.Projects[0].Marks.at(0).Color == "#c86432");
	CHECK(read.Projects[1].Name == "Third");
	REQUIRE(WriteTextFile(file, "{ half a file").IsOk());
	CHECK(ToJson(LoadPreferences(file)) == ToJson(Preferences()));
	CHECK(ToJson(LoadPreferences(folder / "None.json")) == ToJson(Preferences()));

	for (size_t i = 0; i < Preferences::MostProjects + 5; i++)
		read.Remember(folder / std::to_string(i), std::to_string(i));
	CHECK(read.Projects.size() == Preferences::MostProjects);
}

TEST_SUITE_END();
