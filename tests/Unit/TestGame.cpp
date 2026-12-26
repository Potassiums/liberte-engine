#include "Engine/Core/File.h"
#include "Engine/Core/Product.h"
#include "Engine/Game/EngineTypes.h"
#include "Engine/Reflect/Value.h"
#include "Engine/World/Scene.h"
#include "Engine/World/Transform.h"
#include "TemporaryFolder.h"
#include "Unit/SampleComponents.h"

using namespace Engine;
using namespace Engine::Samples;

TEST_SUITE_BEGIN("Game");

TEST_CASE("A project file is read as it was written")
{
	const Tests::TemporaryFolder folder;
	const std::filesystem::path path = folder / s_ProjectFileName;
	ProjectSettings settings{.Name = "Größe", .StartScene = "Scenes/Main.scene", .StepsPerSecond = 120};
	settings.Input.Actions.push_back(
		{.Name = "Jump", .Bindings = {{InputControl::Space}, {InputControl::GamepadSouth}}});
	REQUIRE(SaveProjectFile(path, settings).IsOk());
	const Result<ProjectSettings> read = LoadProjectFile(path);
	REQUIRE_MESSAGE(read.IsOk(), read.GetError().Describe());
	CHECK_EQ(ToJson(*read), ToJson(settings));
}

TEST_CASE("A project file says which version of the engine wrote it")
{
	const Tests::TemporaryFolder folder;
	const std::filesystem::path path = folder / s_ProjectFileName;
	REQUIRE(SaveProjectFile(path, {.Name = "New"}).IsOk());
	Result<ProjectFile> file = ReadProjectFile(path);
	REQUIRE_MESSAGE(file.IsOk(), file.GetError().Describe());
	CHECK_EQ(file->EngineVersion, ProductVersion);
	CHECK_EQ(file->Settings.Name, "New");

	// Those written before it was kept are still good.
	REQUIRE(
		WriteTextFile(path, R"({"kind": "Project", "format": 1, "version": 1, "settings": {"Name": "Old"}})").IsOk());
	file = ReadProjectFile(path);
	REQUIRE_MESSAGE(file.IsOk(), file.GetError().Describe());
	CHECK_EQ(file->EngineVersion, "");
	CHECK_EQ(file->Settings.Name, "Old");
}

TEST_CASE("What is wrong with a project file is said with its place")
{
	const Tests::TemporaryFolder folder;
	const std::filesystem::path path = folder / s_ProjectFileName;
	const auto failureOf = [&](std::string_view text)
	{
		REQUIRE(WriteTextFile(path, text).IsOk());
		const Result<ProjectSettings> read = LoadProjectFile(path);
		const std::string message = read ? "" : read.GetError().Describe();
		CHECK(message.starts_with(PathToUtf8(path)));
		return message.substr(std::min(message.size(), PathToUtf8(path).size() + 1));
	};
	CHECK_EQ(failureOf("[]"), "1:1: this is no project file: \"kind\" has to be \"Project\"");
	CHECK_EQ(
		failureOf(R"({"kind": "Project", "format": 2})"), "1:31: the project has format 2; this program reads up to 1");
	CHECK_EQ(failureOf(R"({"kind": "Project", "format": 1, "version": 9, "settings": {}})"),
		"1:60: settings was written by a newer version (9; this program knows up to 1)");
	CHECK_EQ(failureOf(R"({"kind": "Project", "format": 1, "version": 1, "settings": {}})"),
		"1:60: settings.Name is missing. It has to be a text");
	CHECK_EQ(failureOf("{\"kind\": \"Project\", \"format\": 1, \"version\": 1,\n"
					   "\t\"settings\": {\"Name\": \"A\", \"StepsPerSecond\": 0}}"),
		"2:46: settings.StepsPerSecond has to be a whole number from 1 to 1000, not the number 0");
	CHECK_EQ(failureOf(R"({"kind": "Project", "format": 1, "version": 1, "settings": {"Name": "A"}, "extra": 1})"),
		"1:84: \"extra\" does not belong here");
	CHECK_EQ(failureOf(R"({"kind": "Project", "format": 1, "engine": 3, "version": 1, "settings": {"Name": "A"}})"),
		"1:44: \"engine\" has to be a text: the version that wrote the file");
}

TEST_CASE("A copy of a world is the same in everything and lives on its own")
{
	ComponentRegistry registry;
	AddEngineComponents(registry);
	Register(registry);
	World world(registry);
	const Entity parent = world.Create("Parent");
	const Entity child = world.Create("Child", parent);
	world.Create("First", parent, 0);
	world.Add(parent, Transform{vec3(1, 2, 3)});
	world.Add(child, Everything{.Text = "deep", .Target = world.IdOf(parent), .Keys = {{1, vec2(2, 3)}}});
	CHECK_FALSE(world.Write(child, "some.plugin/Brush", {3, Json::MakeObject({{"Size", 2}})}).IsOk());

	const std::unique_ptr<World> copy = world.Copy();
	const std::string before = WriteJson(SaveScene(world));
	CHECK_EQ(WriteJson(SaveScene(*copy)), before);
	const Entity copied = copy->Find(world.IdOf(child));
	CHECK_EQ(copy->KeptOf(copied)[0].Reason, world.KeptOf(child)[0].Reason);
	copy->TryGet<Everything>(copied)->Keys[0].Time = 9;
	copy->Destroy(copy->Find(world.IdOf(parent)));
	CHECK_EQ(copy->Count(), 0);
	CHECK_EQ(WriteJson(SaveScene(world)), before);
}

namespace
{

// Moves everything with a Transform as the action "Move" says, three metres in a second.
System MakeMover()
{
	return {"Mover", "test", [](StepContext& context)
		{
			const vec2 move = context.Input.Find("Move")->Value;
			context.Content.Each<Transform>([&](Entity, Transform& transform)
				{ transform.Position += vec3(move.x, 0, -move.y) * 3.0f * context.Seconds; });
		}};
}

struct MovingWorld
{
	MovingWorld()
	{
		AddEngineComponents(Registry);
		Settings.Input.Actions.push_back({.Name = "Move",
			.Kind = ActionKind::Vector,
			.Bindings = {{InputControl::D}, {InputControl::W, 1, ActionPart::Y}}});
		auto world = std::make_unique<World>(Registry);
		Mover = world->Create("Mover");
		world->Add<Transform>(Mover);
		Game = std::make_unique<Simulation>(std::move(world), Assets, Settings, std::vector{MakeMover()});
	}
	vec3 Place() const { return Game->Content().TryGet<Transform>(Mover)->Position; }

	ComponentRegistry Registry;
	AssetDatabase Assets;
	ProjectSettings Settings;
	Entity Mover = Entity::None;
	std::unique_ptr<Simulation> Game;
};

} // namespace

TEST_CASE_FIXTURE(MovingWorld, "The same input gives the same game")
{
	for (int i = 0; i < 10; i++)
		Game->Step();
	CHECK_EQ(Place(), vec3(0));
	Game->Push({InputControl::W, 1});
	for (int i = 0; i < 60; i++)
		Game->Step();
	CHECK_EQ(Place().z, doctest::Approx(-3));
	Game->Push({InputControl::W, 0});
	Game->Step();
	CHECK_EQ(Place().z, doctest::Approx(-3));
	CHECK_EQ(Game->StepCount(), 71);
	CHECK_EQ(Game->Seconds(), doctest::Approx(71.0 / 60));

	MovingWorld other;
	other.Game->Push({InputControl::W, 1});
	for (int i = 0; i < 60; i++)
		other.Game->Step();
	CHECK_EQ(other.Place(), Place()); // To the last bit.
}

TEST_CASE_FIXTURE(MovingWorld, "Time is made of whole steps, whatever the frames are")
{
	for (int i = 0; i < 1000; i++)
		Game->Advance(0.001);
	CHECK_GE(Game->StepCount(), 59);
	CHECK_LE(Game->StepCount(), 60);
	CHECK_GT(Game->SecondsToNextStep(), 0);
	CHECK_LE(Game->SecondsToNextStep(), 1.0 / 60);
	const uint64_t before = Game->StepCount();
	Game->Advance(3600); // The computer slept.
	CHECK_LE(Game->StepCount() - before, 16);
}

TEST_CASE_FIXTURE(MovingWorld, "Systems wait behind a Pause Menu, unless they say otherwise")
{
	auto world = std::make_unique<World>(Registry);
	world->Add(world->Create("Pause"), Canvas{.Purpose = CanvasPurpose::PauseMenu});
	int waits = 0, goesOn = 0;
	uint64_t last = 9;
	const std::vector<System> systems = {
		{"Waits", "test", [&](StepContext&) { waits++; }}, {"GoesOn", "test",
															   [&](StepContext& context)
															   {
																   goesOn++;
																   last = context.Step;
															   },
															   true}};
	Game = std::make_unique<Simulation>(std::move(world), Assets, Settings, systems);
	for (int i = 0; i < 3; i++)
		Game->Step();
	CHECK_EQ(waits, 0);
	CHECK_EQ(goesOn, 3);
	CHECK_EQ(last, 0);
	CHECK_EQ(Game->StepCount(), 3);
	CHECK_EQ(Game->Seconds(), 0);
	Game->Push({InputControl::Escape, 1});
	Game->Step();
	CHECK_EQ(waits, 1);
	CHECK_EQ(goesOn, 4);
	CHECK_EQ(last, 1);
	CHECK_EQ(Game->StepCount(), 4);
}

TEST_SUITE_END();
