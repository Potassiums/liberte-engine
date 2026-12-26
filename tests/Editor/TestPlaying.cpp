#include "Editor/SessionFixture.h"
#include "Engine/Core/File.h"
#include "TemporaryFolder.h"

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct PlayFixture : SessionFixture
{
	PlayFixture()
	{
		Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Temporary / "Game")}})));
		Run("Project.Set", R"({"Values": {"Input.Actions": [
			{"Name": "Move", "Kind": "Vector", "Bindings": [
				{"Control": "D"}, {"Control": "W", "Part": "Y"}, {"Control": "GamepadLeftX"}]},
			{"Name": "Look", "Kind": "Vector", "Bindings": [{"Control": "MouseX"}, {"Control": "MouseY", "Part": "Y"}]},
			{"Name": "Jump", "Bindings": [{"Control": "Space"}]}]}})");
		Mover = Create("Mover");
	}
	Json Read(std::string_view id) { return Run("Entity.Read", With(R"({"Entities": [$1]})", {std::string(id)})); }
	double PlaceOf(std::string_view id, size_t axis)
	{
		return Read(id).Find("Entities")->AsArray()[0].Find("InWorld")->Find("Position")->AsArray()[axis].AsReal();
	}
	Json ActionOf(std::string_view name) { return *Run("Play.Read").Find("Actions")->Find(name); }

	Tests::TemporaryFolder Temporary;
	std::string Mover;
};

} // namespace

TEST_SUITE_BEGIN("Playing");

TEST_CASE_FIXTURE(PlayFixture, "Injected pads have distinct local actions")
{
	Run("Project.Set", R"({"Values":{"Input.Players":2}})");
	Run("Play.Start", R"({"Paused":true})");
	Run("Play.Press", R"({"Controls":[{"Device":3,"Control":"GamepadLeftX","Value":-1},
		{"Device":4,"Control":"GamepadLeftX","Value":1}]})");
	Run("Play.Step");
	const Json read = Run("Play.Read");
	const auto& players = read.Find("Players")->AsArray();
	REQUIRE_EQ(players.size(), 2);
	CHECK_EQ(*read.Find("Actions"), *players.front().Find("Actions"));
	CHECK_EQ(players[0].Find("Actions")->Find("Move")->Find("Value")->AsArray()[0].AsReal(), -1);
	CHECK_EQ(players[1].Find("Actions")->Find("Move")->Find("Value")->AsArray()[0].AsReal(), 1);
}

TEST_CASE_FIXTURE(PlayFixture, "A game is stepped with input, read while it runs, and leaves the scene as it was")
{
	const std::string before = Text();
	const uint64_t state = Editor->GetHistory().State();
	Run("Play.Start", R"({"Paused": true})");
	Editor->Advance(10); // It is paused.
	CHECK_EQ(Run("Play.Read").Find("Step")->AsInteger(), 0);
	Run("Play.Press", R"({"Controls": [{"Control": "W"}]})");
	CHECK_EQ(Run("Play.Step", R"({"Frames": 60})").Find("Step")->AsInteger(), 60);
	CHECK_EQ(PlaceOf(Mover, 2), doctest::Approx(-3));
	Run("Play.Press", R"({"Controls": [{"Control": "W", "Value": 0}, {"Control": "GamepadLeftX", "Value": 1}]})");
	Run("Play.Step", R"({"Frames": 20})");
	CHECK_EQ(PlaceOf(Mover, 2), doctest::Approx(-3));
	CHECK_EQ(PlaceOf(Mover, 0), doctest::Approx(1));
	CHECK_EQ(Run("Play.Read").Find("Seconds")->AsReal(), doctest::Approx(80.0 / 60));

	CHECK_EQ(Text(), before); // Even now: it is a copy that is played.
	Run("Play.Stop");
	CHECK_EQ(Text(), before);
	CHECK_EQ(Editor->GetHistory().State(), state);
	CHECK_EQ(PlaceOf(Mover, 0), 0);
	CHECK_EQ(Run("Play.Read").Find("State")->AsString(), "Stopped");
}

TEST_CASE_FIXTURE(PlayFixture, "Presses and the mouse arrive as a person's would")
{
	Run("Play.Start", R"({"Paused": true})");
	Run("Play.Press", R"({"Controls": [{"Control": "Space"}, {"Control": "Space", "Value": 0}]})");
	Run("Play.Step");
	CHECK_EQ(WriteJson(ActionOf("Jump"), JsonStyle::Compact),
		R"({"Value":0,"IsDown":false,"WasPressed":true,"WasReleased":true})");
	Run("Play.MovePointer", R"({"Position": [100, 50]})");
	Run("Play.MovePointer", R"({"Position": [110, 45]})");
	Run("Play.Step");
	CHECK_EQ(WriteJson(*Run("Play.Read").Find("Pointer"), JsonStyle::Compact), "[110,45]");
	CHECK_EQ(WriteJson(*ActionOf("Look").Find("Value"), JsonStyle::Compact), "[110,-45]");
	Run("Play.Step");
	CHECK_EQ(WriteJson(*ActionOf("Look").Find("Value"), JsonStyle::Compact), "[0,0]");
}

TEST_CASE_FIXTURE(PlayFixture, "A running game takes the time that passes")
{
	Run("Play.Start");
	CHECK_EQ(Run("Play.Read").Find("State")->AsString(), "Playing");
	for (int i = 0; i < 10; i++)
		Editor->Advance(0.0501);
	CHECK_EQ(Editor->Game()->StepCount(), 30);
	Run("Play.Pause");
	Editor->Advance(0.1);
	CHECK_EQ(Editor->Game()->StepCount(), 30);
	Run("Play.Resume");
	Editor->Advance(0.1);
	CHECK_EQ(Editor->Game()->StepCount(), 36);
	Run("Play.Step");
	CHECK(Editor->IsPaused());
}

TEST_CASE_FIXTURE(PlayFixture, "What would be lost with the game is refused while it is played")
{
	const std::string refused =
		"the game is being played, and what is changed now would be gone with it. Play.Stop has "
		"to come before ";
	CHECK_EQ(FailureOf("Play.Step"), "no game is being played. Play.Start starts it");
	CHECK_EQ(FailureOf("Play.Press", R"({"Controls": [{"Control": "W"}]})"),
		"no game is being played. Play.Start starts it");
	Run("Edit.BeginGroup", R"({"Label": "Forest"})");
	CHECK_EQ(FailureOf("Play.Start"),
		"the group \"Forest\" is still open. Close it with Edit.EndGroup or Edit.CancelGroup before playing");
	Run("Edit.EndGroup");
	Run("Play.Start");
	CHECK_EQ(FailureOf("Play.Start"), "the game is already being played. Play.Stop ends it");
	CHECK_EQ(FailureOf("Entity.Create"), refused + "Entity.Create");
	CHECK_EQ(FailureOf("Project.Set", R"({"Values": {}})"), refused + "Project.Set");
	CHECK_EQ(FailureOf("Edit.Undo"), refused + "undoing");
	CHECK_EQ(FailureOf("Scene.New", R"({"DiscardChanges": true})"), refused + "beginning a new scene");
	CHECK_EQ(FailureOf("Play.Press", R"({"Controls": [{"Control": "Spase"}]})").substr(0, 40),
		"Play.Press.Controls[0].Control has to be");
	Run("Scene.Save", R"({"Path": "Main.scene"})"); // Harmless: it is the scene that is saved, not the game.
	Run("Play.Stop");
	CHECK_EQ(Tree(), "Mover");
	Run("Edit.Undo");
}

TEST_SUITE_END();
