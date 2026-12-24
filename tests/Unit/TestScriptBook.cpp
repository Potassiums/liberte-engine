// What scripts want to be given, and the component that gives it to them.
#include "Engine/Script/ScriptBook.h"
#include "Engine/World/Scene.h"
#include "Unit/ScriptFixture.h"

#include <chrono>
#include <thread>

TEST_SUITE_BEGIN("ScriptBook");

namespace Engine
{

static constexpr const char* s_Everything = R"(
local Player = {}
Player.Values = {
	{"Speed", 4, Min = 0, Max = 20, Unit = "m/s", Note = "On the ground"},
	{"Lives", 3, Whole = true},
	{"CanFly", false},
	{"Greeting", "Hello"},
	{"Start", Vec3(1, 2, 3)},
	{"Area", Vec2(4, 5)},
	{"Facing", Rotation.Degrees(0, 90, 0)},
	{"Colour", Color(1, 0.5, 0)},
	{"Glow", Color(1, 0.5, 0, 0.25)},
	{"Level", "Easy", Choices = {"Easy", "Hard"}},
	{"Target", Kind = "Entity"},
	{"Shot", Kind = "Sound"},
	{"Shape", Assets.Get("Cube", "Mesh")},
}
function Player:Update() end
function Player:OnTuch() end
return Player
)";

TEST_CASE("The values of a script are known without playing it")
{
	Scripted stage;
	const AssetId script = stage.Write("Player", s_Everything);
	ScriptBook book(stage.Assets);
	const ScriptPage& page = book.Read(script);
	for (const ScriptError& problem : page.Problem)
		FAIL(problem.Describe());
	REQUIRE_EQ(page.Values.size(), 13);
	CHECK_EQ(page.Values[0].Kind, ScriptValueKind::Number);
	CHECK_EQ(page.Values[0].Start, Json(4));
	CHECK_EQ(DescribeValid(page.Values[0]), "a number from 0 to 20 (m/s)");
	CHECK_EQ(page.Values[0].Note, "On the ground");
	CHECK_EQ(page.Values[1].Kind, ScriptValueKind::Whole);
	CHECK_EQ(page.Values[2].Kind, ScriptValueKind::Switch);
	CHECK_EQ(page.Values[3].Kind, ScriptValueKind::Text);
	CHECK_EQ(page.Values[4].Kind, ScriptValueKind::Vector3);
	CHECK_EQ(page.Values[5].Kind, ScriptValueKind::Vector2);
	CHECK_EQ(page.Values[6].Kind, ScriptValueKind::Rotation);
	CHECK_EQ(page.Values[7].Kind, ScriptValueKind::Color);
	CHECK_EQ(MakeField(page.Values[7]).ValueType->Count, 3);
	CHECK_EQ(MakeField(page.Values[8]).ValueType->Count, 4);
	CHECK_EQ(page.Values[9].Kind, ScriptValueKind::Choice);
	CHECK_EQ(page.Values[10].Kind, ScriptValueKind::Entity);
	CHECK(page.Values[10].Start.IsNull());
	CHECK_EQ(page.Values[11].AssetKind, "Sound");
	CHECK_EQ(page.Values[12].AssetKind, "Mesh");
	CHECK_EQ(page.Callbacks, std::vector<std::string>{"Update"});
	REQUIRE_EQ(page.Hints.size(), 1);
	CHECK_CONTAINS(page.Hints[0], "Did you mean 'OnTouch'?");
}

TEST_CASE("Values are set and checked by what the script says")
{
	Scripted stage;
	ScriptUse use{.Script = stage.Write("Player", s_Everything)};
	ScriptBook book(stage.Assets);
	const EntityId somebody = stage.Scene.IdOf(stage.Put("Somebody", {}));
	CHECK(book.SetValue(use, "Speed", 7));
	CHECK(book.SetValue(use, "Target", somebody.ToText()));
	CHECK(book.SetValue(use, "Shape", "Sphere"));
	CHECK(book.SetValue(use, "Level", "Hard"));
	CHECK(book.SetValue(use, "Colour", Json::MakeArray({0, 1, 0})));
	CHECK_EQ(use.Values.size(), 5);
	CHECK_EQ(use.Find("Target")->Entity, somebody);
	CHECK(use.Find("Target")->Value.IsNull());
	CHECK_EQ(stage.Assets.Find(use.Find("Shape")->Asset)->Name, "Sphere");
	CHECK(book.SetValue(use, "Shape", use.Find("Shape")->Asset.ToText()));
	CHECK_EQ(use.Find("Speed")->Value, Json(7));

	const auto refuse = [&](const char* name, const Json& value)
	{
		const Result<void> good = book.SetValue(use, name, value);
		REQUIRE_FALSE(good);
		return good.GetError().Message;
	};
	CHECK_CONTAINS(refuse("Speed", 70), "from 0 to 20");
	CHECK_CONTAINS(refuse("Speed", "fast"), "Speed");
	CHECK_CONTAINS(refuse("Lives", 1.5), "whole number");
	CHECK_CONTAINS(refuse("Level", "Hart"), "Did you mean 'Hard'?");
	CHECK_CONTAINS(refuse("Shape", "Spere"), "Did you mean 'Sphere'?");
	CHECK_CONTAINS(refuse("Shape", "Scripts/Player.lua"), "is of the kind Script");
	CHECK_CONTAINS(refuse("Sped", 5), "Did you mean 'Speed'?");
	CHECK_EQ(use.Find("Speed")->Value, Json(7));
	CHECK(book.SetValue(use, "Speed", Json()));
	CHECK_FALSE(use.Find("Speed"));
}

TEST_CASE("What is set for a script comes to it, of every kind")
{
	Scripted stage;
	ScriptBook book(stage.Assets);
	ScriptUse use{.Script = stage.Write("Player", s_Everything)};
	const Entity somebody = stage.Put("Somebody", {});
	REQUIRE(book.SetValue(use, "Speed", 7));
	REQUIRE(book.SetValue(use, "Target", stage.Scene.IdOf(somebody).ToText()));
	REQUIRE(book.SetValue(use, "Colour", Json::MakeArray({0, 1, 0})));
	const Entity player = stage.Put("Player", {use});
	const Entity other = stage.Put("Other", {{.Script = use.Script}});
	stage.Play();
	stage.Step();
	stage.ExpectNoProblems();
	CHECK_EQ(stage.Run("self.Speed == 7 and self.Target.Name == 'Somebody' and self.Colour == Color(0, 1, 0)", player),
		Json(true));
	CHECK_EQ(stage.Run("self.Speed == 4 and math.type(self.Lives) == 'integer' and self.CanFly == false", other),
		Json(true));
	CHECK_EQ(stage.Run("self.Start == Vec3(1, 2, 3) and self.Area == Vec2(4, 5) and self.Level == 'Easy'", other),
		Json(true));
	CHECK_EQ(
		stage.Run("self.Facing:Angle(Rotation.Degrees(0, 90, 0)) < 0.1 and self.Glow.a == 0.25", other), Json(true));
	CHECK_EQ(stage.Run("self.Target == nil and self.Shot == nil and self.Shape == Assets.Get('Cube', 'Mesh')", other),
		Json(true));

	// A scene keeps all of it, and a copy of both leads to the copy.
	Result<LoadedScene> loaded = LoadScene(stage.Registry, SaveScene(stage.Scene), "Test.scene");
	REQUIRE(loaded);
	CHECK(loaded->Problems.empty());
	const Scripts* same = loaded->Content->TryGet<Scripts>(loaded->Content->Find(stage.Scene.IdOf(player)));
	REQUIRE(same);
	CHECK_EQ(same->List[0], use);
}

TEST_CASE("What does not fit any more is told, and does no harm")
{
	Scripted stage;
	ScriptBook book(stage.Assets);
	ScriptUse use{.Script = stage.Write("Player", s_Everything)};
	REQUIRE(book.SetValue(use, "Speed", 7));
	REQUIRE(book.SetValue(use, "Level", "Hard"));
	const Entity player = stage.Put("Player", {use});
	const Scripts& scripts = *stage.Scene.TryGet<Scripts>(player);
	CHECK(book.Check(scripts).empty());

	stage.Write("Player", "local Player = {}\nPlayer.Values = { {'Speed', 3, Max = 5} }\nreturn Player");
	const std::vector<std::string> wrong = book.Check(scripts);
	REQUIRE_EQ(wrong.size(), 2);
	CHECK_CONTAINS(wrong[0], "Speed");
	CHECK_CONTAINS(wrong[1], "no value 'Level' any more");
	stage.Play();
	stage.Step();
	stage.ExpectNoProblems();
	CHECK_EQ(stage.Run("self.Speed", player), Json(3));

	stage.Write("Player", "local Player = {\nreturn Player");
	const ScriptPage& page = book.Read(use.Script);
	REQUIRE_EQ(page.Problem.size(), 1);
	CHECK_EQ(page.Problem[0].What.File, "Scripts/Player.lua");
	CHECK_EQ(page.Values.size(), 1); // As they were, so that Details can go on showing them.
	CHECK_CONTAINS(book.Check(scripts).at(0), "Scripts/Player.lua");
}

TEST_CASE("The book is read again when a file changes that a script requires")
{
	Scripted stage;
	stage.Write("Common", "return { Speed = 4 }");
	const AssetId script = stage.Write("Player", R"(
local Common = require "Scripts/Common"
return { Values = { {"Speed", Common.Speed} } }
)");
	const AssetId lost = stage.Write("Lost", "require 'Scripts/Later'\nreturn { Values = { {'Speed', 1} } }");
	ScriptBook book(stage.Assets);
	CHECK_EQ(book.Read(script).Values.at(0).Start, Json(4));
	CHECK_CONTAINS(book.Read(lost).Problem.at(0).What.Message, "Scripts/Later.lua");
	stage.Write("Common", "return { Speed = 5 }");
	CHECK_EQ(book.Read(script).Values.at(0).Start, Json(5));
	stage.Write("Later", "return {}");
	CHECK(book.Read(lost).Problem.empty());
	CHECK_EQ(book.Read(lost).Values.size(), 1);
}

TEST_CASE("A text is checked before it is in a file")
{
	Scripted stage;
	ScriptBook book(stage.Assets);
	CHECK(book.Check("return { Values = { {'Speed', 4} } }", "Scripts/New.lua").Problem.empty());
	const ScriptPage page = book.Check("local x = \n\nreturn {}", "Scripts/New.lua");
	REQUIRE_EQ(page.Problem.size(), 1);
	CHECK_EQ(page.Problem[0].What.File, "Scripts/New.lua");
	CHECK_EQ(page.Problem[0].What.Line, 3);
	CHECK(book.Check(MakeScriptStart("My great script 2"), "Scripts/New.lua").Problem.empty());
	CHECK(book.Check(MakeScriptStart("!"), "Scripts/New.lua").Problem.empty());
	CHECK_CONTAINS(MakeScriptStart("door"), "local Door = {}");
}

TEST_CASE("What another program saves is noticed without looking for new files")
{
	Scripted stage;
	const AssetId first = stage.Write("First", "return { 1 }");
	const AssetId second = stage.Write("Second", "return { 2 }");
	CHECK_FALSE(stage.Assets.FollowChanges("Script", 10));
	REQUIRE(WriteTextFile(stage.Folder / "Scripts/Second.lua", "return { 3 }"));
	const uint32_t before[] = {stage.Assets.Find(first)->Version, stage.Assets.Find(second)->Version};
	CHECK_FALSE(stage.Assets.FollowChanges("Script", 10)); // It may be written at this very moment.
	std::this_thread::sleep_for(std::chrono::milliseconds(150));
	CHECK_FALSE(stage.Assets.FollowChanges("Mesh", 10));
	CHECK_FALSE(stage.Assets.FollowChanges("Script", 1)); // One after the other.
	CHECK(stage.Assets.FollowChanges("Script", 1));
	CHECK_FALSE(stage.Assets.FollowChanges("Script", 10));
	CHECK_EQ(stage.Assets.Find(first)->Version, before[0]);
	CHECK_GT(stage.Assets.Find(second)->Version, before[1]);
	CHECK_EQ((*stage.Assets.Load<Script>(second))->Text, "return { 3 }");
	std::filesystem::remove(stage.Folder / "Scripts/Second.lua");
	CHECK_FALSE(stage.Assets.FollowChanges("Script", 10));
}

} // namespace Engine
