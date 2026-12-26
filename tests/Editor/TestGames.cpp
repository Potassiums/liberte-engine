// Whole games, from the project's files to what the player does: one that is made of scripts alone, one that uses
// everything there is, and one that an agent makes from nothing.
#include "Editor/Automation/McpServer.h"
#include "Editor/ProjectFixture.h"
#include "Engine/Script/ScriptApi.h"
#include "Engine/World/ComponentRegistry.h"

#include <chrono>
#include <format>
#include <map>
#include <thread>

using namespace Engine;
using namespace Engine::Editor;

TEST_SUITE_BEGIN("Games");

namespace
{

struct Lanterns : ProjectFixture
{
	Lanterns()
		: ProjectFixture("Lanterns")
	{
	}
	// Somebody goes to the nearest lantern again and again, and at last stands still. What happened, line by line.
	std::string Play(uint64_t seed)
	{
		Start(seed);
		std::string all;
		for (int i = 0; i < 240; i++)
		{
			const Json way = Ask(R"(
				local here, nearest = World.Find("Player").WorldPosition, nil
				for _, lantern in ipairs(World.FindAll("Lantern")) do
					local way = lantern.WorldPosition - here
					if not nearest or way:Length() < nearest:Length() then nearest = way end
				end
				return nearest or Vec3())");
			const double x = way.AsArray()[0].AsReal(), z = way.AsArray()[2].AsReal();
			std::set<std::string> keys;
			if (i < 200 && std::abs(x) > 0.3)
				keys.insert(x < 0 ? "A" : "D");
			if (i < 200 && std::abs(z) > 0.3)
				keys.insert(z < 0 ? "W" : "S");
			Hold(keys);
			Step(6);
			all += Ask(R"(string.format("%d %d %d %s %s", Shared.Round, Shared.Score, Shared.Best,
				World.Find("Player").WorldPosition, World.Find("Shadow").WorldPosition))")
					   .AsString() +
				   "\n";
		}
		ExpectNoProblems();
		return all;
	}
};

uint64_t CallsOf(std::string_view owner, std::string_view name)
{
	const ApiEntry* entry = GetScriptApi().Find(owner, name);
	REQUIRE(entry);
	return *entry->Calls;
}

} // namespace

TEST_CASE("A game of scripts alone is played, lost and begun again, and comes out the same every time")
{
	Lanterns stage;
	const uint64_t taken = CallsOf("Sound", "PlayAt"), lost = CallsOf("Sound", "Play");
	const std::string first = stage.Play(1);
	const int64_t rounds = stage.Ask("Shared.Round").AsInteger(), best = stage.Ask("Shared.Best").AsInteger();
	CHECK_GE(rounds, 3);
	CHECK_GE(best, 3);
	CHECK_LT(stage.Ask("Shared.Score").AsInteger(), best); // It begins at 0 each time, and the best one stays.
	CHECK_GE(CallsOf("Sound", "PlayAt") - taken, static_cast<uint64_t>(best));
	const bool isOver = stage.Ask("World.Find('Rules'):Script('Rules').IsOver").AsBool();
	CHECK_EQ(CallsOf("Sound", "Play") - lost, static_cast<uint64_t>(isOver ? rounds : rounds - 1));
	stage.Run("Play.Stop");
	CHECK_EQ(stage.Play(1), first);
	stage.Run("Play.Stop");
	CHECK_NE(stage.Play(2), first);
}

TEST_CASE("The feature test project uses every component and every function of scripts")
{
	std::map<const uint64_t*, uint64_t> before;
	for (const ApiEntry& entry : GetScriptApi().Entries)
		for (const uint64_t* calls : {entry.Calls, entry.SetCalls})
			if (calls)
				before[calls] = *calls;

	ProjectFixture stage("Features");
	stage.Start();
	stage.Step(20);
	stage.Hold({"Space"});
	stage.Step(2);
	stage.Run("Play.MovePointer", R"({"Position": [30, 40]})");
	stage.Hold({"Space", "D", "W"});
	stage.Step(2);
	stage.Hold({"D", "W"});
	stage.Step(10);
	const std::filesystem::path changed = stage.Folder() / "Scripts/Changed.lua";
	REQUIRE(WriteTextFile(changed, *ReadTextFile(changed) + "\n-- Changed.\n"));
	stage.Run("Asset.Refresh");
	bool isClicked = false;
	for (int i = 0; i < 60 && !stage.Editor->Game()->WantsToQuit(); i++)
	{
		stage.Step(10);
		const Json button = isClicked ? Json() : stage.Ask("Shared.WantsClick");
		if (button.IsNull())
			continue;
		stage.Run("Play.Click", R"({"Entity": ")" + button.AsString() + "\"}");
		isClicked = true;
	}
	stage.ExpectNoProblems();
	CHECK_MESSAGE(stage.Editor->Game()->WantsToQuit(), "done are only: ",
		stage
			.Ask("local all = {} for name in pairs(Shared.Done) do all[#all + 1] = name end table.sort(all) "
				 "return table.concat(all, ' ')")
			.AsString());

	std::string unused;
	for (const ApiEntry& entry : GetScriptApi().Entries)
	{
		if (entry.Calls && *entry.Calls == before[entry.Calls])
			unused += "\n" + entry.Describe();
		if (entry.SetCalls && *entry.SetCalls == before[entry.SetCalls])
			unused += "\n" + entry.Describe() + " = ...";
	}
	CHECK_MESSAGE(unused.empty(), "add a use of these to a script in tests/Projects/Features:", unused);

	std::set<std::string> used;
	for (const char* scene : {"Scenes/Main.scene", "Scenes/Other.scene"})
	{
		const Result<Json> file = ReadJson(*ReadTextFile(stage.Folder() / scene));
		REQUIRE(file.IsOk());
		for (const Json& entity : file->Find("entities")->AsArray())
			if (const Json* components = entity.Find("components")) // A copy of a prefab has what is different.
				for (const auto& [name, component] : components->AsObject())
					used.insert(name);
	}
	ComponentRegistry engine;
	AddEngineComponents(engine);
	std::string missing;
	for (const ComponentType* type : engine.All())
		if (!used.contains(type->Description.Name))
			missing += "\n" + type->Description.Name;
	CHECK_MESSAGE(missing.empty(), "put these into a scene of tests/Projects/Features:", missing);
}

namespace
{

struct Agent : SessionFixture // It has nothing but the tools.
{
	Agent()
		: SessionFixture(MakeEngineSystems()),
		  Server([this](std::string_view command, const Json& arguments) { return Editor->Run(command, arguments); })
	{
	}
	Json Use(const std::string& tool, const std::string& arguments)
	{
		INFO(tool << " " << arguments);
		const std::string answer = Server.Answer(R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":")" +
												 tool + R"(","arguments":)" + arguments + "}}");
		const Json result = *ReadJson(answer)->Find("result");
		const std::string text = result.Find("content")->AsArray()[0].Find("text")->AsString();
		if (const Json* isError = result.Find("isError"); isError && isError->AsBool())
			FAIL_CHECK(text);
		return *ReadJson(text);
	}
	std::string Make(const std::string& arguments)
	{
		return Use("Entity_Create", arguments).Find("Entity")->AsString();
	}
	Json Ask(const std::string& lua)
	{
		return *Use("Script_Run", WriteJson(Json::MakeObject({{"Text", lua}}))).Find("Value");
	}
	McpServer Server;
};

} // namespace

TEST_CASE("An agent makes a game, plays it, and mends it while it runs")
{
	Tests::TemporaryFolder folder;
	Agent agent;
	agent.Use("Project_Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(folder / "Catch")}})));
	agent.Use("Project_Set", R"({"Values": {"StartScene": "Scenes/Main.scene", "Input.Actions": [
		{"Name": "Steer", "Kind": "Axis", "Bindings": [{"Control": "D"}, {"Control": "A", "Scale": -1}]}]}})");

	// Apples fall, a basket catches them, and the third that is missed ends the game. There is a slip in the first try.
	Json made = agent.Use("Script_Create", WriteJson(Json::MakeObject({{"Path", "Scripts/Apple.lua"}, {"Text", R"(
local Apple = {}
Apple.Values = { {"Speed", 3, Min = 0, Unit = "m/s"} }

function Apple:Update(seconds)
	local place = self.Entity.WorldPosition - Vec3(0, self.Speed * seconds, 0)
	self.Entity.WorldPosition = place
	if place.y > 0.5 then return end
	local isCaught = math.abs(place.x - World.Find("Basket").WorldPosition.x) < 0.8
	World.Find("Game"):Script("Rules"):Landed(isCaught
	self.Entity:Destroy()
end

return Apple
)"}})));
	REQUIRE(made.Find("Problem")->IsObject());
	CHECK_EQ(made.Find("Problem")->Find("Line")->AsInteger(), 11);
	agent.Use("Script_Replace",
		R"lua({"Script": "Scripts/Apple.lua", "Old": "Landed(isCaught", "New": "Landed(isCaught)"})lua");

	agent.Use("Script_Create", WriteJson(Json::MakeObject({{"Path", "Scripts/Rules.lua"}, {"Text", R"(
local Rules = {}

function Rules:Create()
	Shared.Games = (Shared.Games or 0) + 1
	self.Caught, self.Missed = 0, 0
	self:Every(1, self.Drop)
end

function Rules:Drop()
	local apple = World.Create("Apple", {
		Transform = { Position = Vec3(math.random(-3, 3), 5, 0), Scale = Vec3(0.4) },
		MeshRenderer = { Mesh = "Sphere" },
	})
	apple:AddScript("Scripts/Apple.lua")
end

function Rules:Landed(isCaught)
	if isCaught then
		self.Caught = self.Caught + 1
		return
	end
	self.Missed = self.Missed + 1
	if self.Missed == 3 then
		World.Reload()
	end
end

return Rules
)"}})));
	agent.Use("Script_Create", WriteJson(Json::MakeObject({{"Path", "Scripts/Basket.lua"}, {"Text", R"(
local Basket = {}
Basket.Values = { {"Speed", 6, Min = 0, Unit = "m/s"} }

function Basket:FixedUpdate(seconds)
	local place = self.Entity.Transform.Position
	self.Entity.Transform.Position = place + Vec3(Input.Value("Steer") * self.Speed * seconds, 0, 0)
end

return Basket
)"}})));
	const Json checked = agent.Use("Script_Check", "{}");
	CHECK_EQ(WriteJson(*checked.Find("Scripts"), JsonStyle::Compact), "[]");

	const std::string game = agent.Make(R"({"Name": "Game"})");
	const std::string basket = agent.Make(R"({"Name": "Basket", "Components": {"Transform": {}}})");
	agent.Make(R"({"Name": "Camera", "Components": {"Transform": {"Position": [0, 2.5, 9]}, "Camera": {}}})");
	agent.Use("Script_Attach", Agent::With(R"({"Entities": [$1], "Script": "Scripts/Rules.lua"})", {game}));
	agent.Use("Script_Attach",
		Agent::With(R"({"Entities": [$1], "Script": "Scripts/Basket.lua", "Values": {"Speed": 8}})", {basket}));
	agent.Use("Scene_Save", R"({"Path": "Scenes/Main.scene"})");

	agent.Use("Play_Start", R"({"Paused": true, "Seed": 7})");
	const auto catchApples = [&](int seconds)
	{
		for (int i = 0; i < seconds * 6; i++)
		{
			const double way = agent
								   .Ask(R"(
				local apple = World.Find("Apple")
				return apple and apple.WorldPosition.x - World.Find("Basket").WorldPosition.x or 0)")
								   .AsReal();
			agent.Use("Play_Press",
				std::format(R"({{"Controls": [{{"Control": "D", "Value": {}}}, {{"Control": "A", "Value": {}}}]}})",
					way > 0.2 ? 1 : 0, way < -0.2 ? 1 : 0));
			agent.Use("Play_Step", R"({"Frames": 10})");
		}
	};
	const auto ofRules = [&](const std::string& what)
	{ return agent.Ask("World.Find('Game'):Script('Rules')." + what).AsInteger(); };
	catchApples(8);
	CHECK_EQ(ofRules("Caught"), 6); // The first came down after two and a half seconds.
	CHECK_EQ(ofRules("Missed"), 0);

	// It breaks something, reads what is wrong, and mends it. The game goes on from where it was.
	agent.Use("Script_Replace",
		R"({"Script": "Scripts/Rules.lua", "Old": "self.Caught = self.Caught + 1", "New": "self.Caught = self.Cuaght + 1"})");
	catchApples(2);
	const Json problems = agent.Use("Script_Problems", "{}");
	REQUIRE_EQ(problems.Find("Problems")->AsArray().size(), 1);
	const Json& problem = problems.Find("Problems")->AsArray()[0];
	CHECK_EQ(problem.Find("File")->AsString(), "Scripts/Rules.lua");
	CHECK_EQ(problem.Find("Line")->AsInteger(), 20);
	agent.Use("Script_Replace", R"({"Script": "Scripts/Rules.lua", "Old": "self.Cuaght", "New": "self.Caught"})");
	catchApples(3);
	CHECK_EQ(agent.Use("Script_Problems", "{}").Find("Problems")->AsArray().size(), 0);
	CHECK_GT(ofRules("Caught"), 8);
	CHECK_EQ(agent.Ask("Shared.Games").AsInteger(), 1);

	agent.Use("Play_Press", R"({"Controls": [{"Control": "D", "Value": 1}, {"Control": "A", "Value": 0}]})");
	agent.Use("Play_Step", R"({"Frames": 300})"); // Far away from all of them.
	CHECK_EQ(agent.Ask("Shared.Games").AsInteger(), 2);
	CHECK_EQ(ofRules("Caught"), 0);
}
