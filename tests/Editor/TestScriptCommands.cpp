// What agents and people do with scripts: write them, find what is wrong with them, and see them in a game.
#include "Editor/Script/ApiText.h"
#include "Editor/SessionFixture.h"
#include "Engine/Core/File.h"
#include "Engine/Script/Script.h"
#include "TemporaryFolder.h"

#include <chrono>
#include <doctest/doctest.h>
#include <set>
#include <thread>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

constexpr const char* s_Counter = R"(local Counter = {}
Counter.Values = {
	{"Start", 1, Min = 0, Max = 100, Note = "Where it begins"},
	{"Goal", Kind = "Entity"},
	{"Shape", Kind = "Mesh"},
}
function Counter:Create()
	self.Count = self.Start
end
function Counter:Update()
	self.Count = self.Count + 1
end
return Counter
)";

struct ScriptFixture : SessionFixture
{
	ScriptFixture()
		: SessionFixture(MakeEngineSystems())
	{
		Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Temporary / "Game")}})));
	}
	Json Make(std::string_view path, std::string_view text)
	{
		return Run("Script.Create", WriteJson(Json::MakeObject({{"Path", path}, {"Text", text}})));
	}
	std::string FileText(const char* path) const { return *ReadTextFile(Temporary / "Game" / path); }
	Json RunLine(std::string_view text, std::string_view entity = {})
	{
		Json arguments = Json::MakeObject({{"Text", text}});
		if (!entity.empty())
			arguments.Set("Entity", entity);
		return *Run("Script.Run", WriteJson(arguments)).Find("Value");
	}
	static bool Has(std::string_view text, std::string_view part) { return text.find(part) != std::string_view::npos; }

	Tests::TemporaryFolder Temporary;
};

const std::string& Message(const Json& answer)
{
	static const std::string s_None = "no problem";
	const Json* problem = answer.Find("Problem");
	return problem && problem->IsObject() ? problem->Find("Message")->AsString() : s_None;
}

} // namespace

TEST_SUITE_BEGIN("ScriptCommands");

TEST_CASE_FIXTURE(ScriptFixture, "A script is made, read, changed and brought back")
{
	const Json made = Make("Scripts/Counter.lua", s_Counter);
	CHECK(made.Find("Problem")->IsNull());
	CHECK_EQ(made.Find("Path")->AsString(), "Scripts/Counter.lua");
	const Json read = Run("Script.Read", R"({"Script": "Scripts/Counter.lua"})");
	CHECK_EQ(read.Find("Text")->AsString(), s_Counter);
	CHECK_EQ(WriteJson(*read.Find("Callbacks"), JsonStyle::Compact), R"(["Create","Update"])");
	const Json& start = read.Find("Values")->AsArray().at(0);
	CHECK_EQ(start.Find("Valid")->AsString(), "a number from 0 to 100");
	CHECK_EQ(start.Find("Note")->AsString(), "Where it begins");
	CHECK_EQ(read.Find("Values")->AsArray().at(2).Find("Kind")->AsString(), "Mesh");

	// By its id as well, and with the place of a mistake.
	const std::string id = made.Find("Asset")->AsString();
	const Json changed =
		Run("Script.Replace", With(R"({"Script": $1, "Old": "self.Count + 1", "New": "self.Count + "})", {id}));
	CHECK_EQ(changed.Find("Problem")->Find("Line")->AsInteger(), 12);
	CHECK_EQ(changed.Find("Problem")->Find("File")->AsString(), "Scripts/Counter.lua");
	CHECK(Has(FileText("Scripts/Counter.lua"), "self.Count + \n"));
	Run("Edit.Undo");
	CHECK_EQ(FileText("Scripts/Counter.lua"), s_Counter);
	CHECK(Run("Script.Read", R"({"Script": "Scripts/Counter.lua"})").Find("Problem")->IsNull());
	Run("Edit.Redo");
	CHECK_NE(FileText("Scripts/Counter.lua"), s_Counter);

	Run("Script.Write", R"({"Script": "Scripts/Counter.lua", "Text": "return {}"})");
	CHECK_EQ(FileText("Scripts/Counter.lua"), "return {}");
	CHECK_EQ(Run("Editor.State").Find("Undo")->AsString(), "Write a script");
}

TEST_CASE_FIXTURE(ScriptFixture, "What cannot be done with a script is told")
{
	Make("Scripts/Counter.lua", s_Counter);
	const std::string tree = Create("Tree");
	CHECK(Has(FailureOf("Script.Create", R"({"Path": "Scripts/New.txt"})"), "has to end in .lua"));
	CHECK(Has(FailureOf("Script.Create", R"({"Path": "Scripts/Counter.lua"})"), "Scripts/Counter.lua"));
	CHECK(Has(FailureOf("Script.Read", R"({"Script": "Scripts/Conter.lua"})"), "Did you mean 'Scripts/Counter.lua'?"));
	const auto replace = [&](const char* old)
	{
		return FailureOf("Script.Replace",
			WriteJson(Json::MakeObject({{"Script", "Scripts/Counter.lua"}, {"Old", old}, {"New", ""}})));
	};
	CHECK(Has(replace("nothing like it"), "is not in Scripts/Counter.lua"));
	CHECK(Has(replace(""), "is not in Scripts/Counter.lua"));
	CHECK(Has(replace("self.Count"), "more than once"));
	CHECK(Has(FailureOf("Script.Detach", With(R"({"Entities": [$1], "Script": "Scripts/Counter.lua"})", {tree})),
		"Tree does not have the script Scripts/Counter.lua"));
	CHECK(Has(FailureOf("Script.Run", R"({"Text": "1"})"), "no game is being played"));
	CHECK(Has(FailureOf("Script.Problems"), "no game is being played"));
	CHECK(Has(FailureOf("Script.Api", R"({"Find": "Teleport"})"), "Teleport"));
	Run("Script.Attach", With(R"({"Entities": [$1], "Script": "Scripts/Counter.lua"})", {tree}));
	CHECK(Has(FailureOf("Script.Attach", With(R"({"Entities": [$1], "Script": "Scripts/Counter.lua"})", {tree})),
		"already. Script.SetValues"));
}

TEST_CASE_FIXTURE(ScriptFixture, "A new script runs as it is, and is there to be filled in")
{
	const Json made = Run("Script.Create", R"({"Path": "Scripts/Spinner.lua"})");
	CHECK(made.Find("Problem")->IsNull());
	CHECK(made.Find("Hints")->AsArray().empty());
	CHECK(Has(FileText("Scripts/Spinner.lua"), "local Spinner = {}"));
	Run("Asset.Create", R"({"Path": "Scripts/Other.lua"})"); // As the Content Browser does it.
	CHECK(Has(FileText("Scripts/Other.lua"), "local Other = {}"));

	const std::string box = Create("Box");
	Run("Script.Attach", With(R"({"Entities": [$1], "Script": "Scripts/Spinner.lua"})", {box}));
	Run("Play.Start", R"({"Paused": true})");
	Run("Play.Step", R"({"Frames": 60})");
	CHECK(RunLine("entity.Transform.Rotation:Angle(Rotation.Degrees(0, 0, 0)) < 0.01", box).AsBool());
	CHECK(Run("Script.Problems").Find("Problems")->AsArray().empty());
	Run("Play.Stop");

	// Its parts are where the game looks for them.
	std::string text = FileText("Scripts/Spinner.lua");
	const auto fill = [&](std::string_view after, std::string_view with)
	{
		const size_t at = text.find(after);
		REQUIRE_NE(at, std::string::npos);
		text.insert(at + after.size(), with);
	};
	fill("Spinner.Values = {\n", "\t{\"Speed\", 45},\n");
	fill("function Spinner:Update(seconds)\n",
		"\tlocal transform = self.Entity.Transform\n"
		"\ttransform.Rotation = Rotation.Around(Vec3(0, 1, 0), self.Speed * seconds) * transform.Rotation\n");
	Run("Script.Write", WriteJson(Json::MakeObject({{"Script", "Scripts/Spinner.lua"}, {"Text", text}})));
	Run("Script.SetValues",
		With(R"({"Entities": [$1], "Script": "Scripts/Spinner.lua", "Values": {"Speed": 90}})", {box}));
	Run("Play.Start", R"({"Paused": true})");
	Run("Play.Step", R"({"Frames": 60})");
	CHECK(RunLine("entity.Transform.Rotation:Angle(Rotation.Degrees(0, 90, 0)) < 0.01", box).AsBool());
	CHECK(Run("Script.Problems").Find("Problems")->AsArray().empty());
}

TEST_CASE_FIXTURE(ScriptFixture, "Entities get scripts and their values, one step of the history each")
{
	Make("Scripts/Counter.lua", s_Counter);
	const std::string tree = Create("Tree"), bush = Create("Bush");
	const std::string before = Text();
	const Json attached = Run("Script.Attach",
		With(
			R"({"Entities": [$1], "Script": "Scripts/Counter.lua", "Values": {"Start": 5, "Goal": $2, "Shape": "Cube"}})",
			{tree, bush}));
	CHECK_EQ(attached.Find("Entities")->AsArray().at(0).Find("Values")->Find("Start")->AsReal(), 5);
	CHECK_EQ(attached.Find("Entities")->AsArray().at(0).Find("Values")->Find("Goal")->AsString(), bush);
	CHECK_EQ(Get<Scripts>(tree).List.at(0).Values.size(), 3);
	CHECK_EQ(Get<Scripts>(tree).List.at(0).Find("Goal")->Entity.ToText(), bush);

	Run("Script.SetValues",
		With(R"({"Entities": [$1], "Script": "Scripts/Counter.lua", "Values": {"Start": null}})", {tree}));
	CHECK_FALSE(Get<Scripts>(tree).List.at(0).Find("Start"));
	Run("Edit.Undo");
	CHECK_EQ(Get<Scripts>(tree).List.at(0).Find("Start")->Value, Json(5));
	CHECK(Has(FailureOf("Script.SetValues",
				  With(R"({"Entities": [$1], "Script": "Scripts/Counter.lua", "Values": {"Start": 500}})", {tree})),
		"from 0 to 100"));

	Run("Script.Detach", With(R"({"Entities": [$1], "Script": "Scripts/Counter.lua"})", {tree}));
	CHECK_EQ(Text(), before); // The component goes with the last of them.
	Run("Edit.Undo");
	CHECK_EQ(Get<Scripts>(tree).List.size(), 1);
	// Also when the file is gone.
	// Several, which are called in their order.
	Make("Scripts/Second.lua", "return {}");
	Run("Script.Attach", With(R"({"Entities": [$1, $2], "Script": "Scripts/Second.lua"})", {tree, bush}));
	CHECK_EQ(Get<Scripts>(tree).List.size(), 2);
	CHECK_EQ(Get<Scripts>(bush).List.size(), 1);
	const Json moved =
		Run("Script.Reorder", With(R"({"Entities": [$1], "Script": "Scripts/Second.lua", "By": -5})", {tree}));
	CHECK_EQ(moved.Find("Entities")->AsArray().at(0).Find("Index")->AsInteger(), 0);
	CHECK(Get<Scripts>(tree).List.at(0).Values.empty());
	Run("Script.Switch",
		With(R"({"Entities": [$1, $2], "Script": "Scripts/Second.lua", "IsOn": false})", {tree, bush}));
	CHECK_FALSE(Get<Scripts>(tree).List.at(0).IsOn);
	CHECK(Get<Scripts>(tree).List.at(1).IsOn);
	CHECK_FALSE(Get<Scripts>(bush).List.at(0).IsOn);
	CHECK(Has(FailureOf("Script.Switch",
				  With(R"({"Entities": [$1], "Script": "Scripts/Counter.lua", "IsOn": false})", {bush})),
		"Bush does not have the script"));
	for (int i = 0; i < 3; i++)
		Run("Edit.Undo");

	const std::string id = Get<Scripts>(tree).List.at(0).Script.ToText();
	std::filesystem::remove(Temporary / "Game/Scripts/Counter.lua");
	Run("Asset.Refresh");
	Run("Script.Detach", With(R"({"Entities": [$1], "Script": $2})", {tree, id}));
	CHECK_EQ(Text(), before);
}

TEST_CASE_FIXTURE(ScriptFixture, "Mistakes are found without playing")
{
	Make("Scripts/Counter.lua", s_Counter);
	Make("Scripts/Broken.lua", "local Broken = {\nreturn Broken");
	Make("Scripts/Typo.lua", "return { Updaet = function() end }");
	const std::string tree = Create("Tree");
	Run("Script.Attach",
		With(R"({"Entities": [$1], "Script": "Scripts/Counter.lua", "Values": {"Start": 5}})", {tree}));
	Json all = Run("Script.Check");
	CHECK_EQ(all.Find("Count")->AsInteger(), 3);
	REQUIRE_EQ(all.Find("Scripts")->AsArray().size(), 2);
	CHECK_EQ(all.Find("Scripts")->AsArray()[0].Find("Path")->AsString(), "Scripts/Broken.lua");
	CHECK(Has(all.Find("Scripts")->AsArray()[1].Find("Hints")->AsArray().at(0).AsString(), "Did you mean 'Update'?"));
	CHECK(all.Find("Entities")->AsArray().empty());

	Run("Script.Replace", R"({"Script": "Scripts/Counter.lua", "Old": "Max = 100", "New": "Max = 3"})");
	all = Run("Script.Check");
	REQUIRE_EQ(all.Find("Entities")->AsArray().size(), 1);
	CHECK_EQ(all.Find("Entities")->AsArray()[0].Find("Name")->AsString(), "Tree");

	CHECK_EQ(Message(Run("Script.Check", R"({"Script": "Scripts/Counter.lua"})")), "no problem");
	CHECK_NE(Message(Run("Script.Check", R"({"Script": "Scripts/Counter.lua", "Text": "retrun {}"})")), "no problem");
	CHECK_EQ(Message(Run("Script.Check", R"({"Text": "return {}"})")), "no problem");
}

TEST_CASE_FIXTURE(ScriptFixture, "A script is mended while the game is played")
{
	Make("Scripts/Counter.lua", s_Counter);
	const std::string tree = Create("Tree");
	Run("Script.Attach",
		With(R"({"Entities": [$1], "Script": "Scripts/Counter.lua", "Values": {"Start": 10}})", {tree}));
	Run("Play.Start", R"({"Paused": true})");
	Json step = Run("Play.Step", R"({"Frames": 5})");
	CHECK_EQ(step.Find("StoppedScripts")->AsInteger(), 0);
	CHECK_FALSE(step.Find("HasEnded")->AsBool());
	CHECK_EQ(RunLine("self.Count", tree).AsReal(), 15);

	Run("Script.Replace",
		R"({"Script": "Scripts/Counter.lua", "Old": "self.Count + 1", "New": "self.Count + self.Stride"})");
	step = Run("Play.Step");
	CHECK_EQ(step.Find("StoppedScripts")->AsInteger(), 1);
	const Json problems = Run("Script.Problems");
	REQUIRE_EQ(problems.Find("Problems")->AsArray().size(), 1);
	const Json& problem = problems.Find("Problems")->AsArray()[0];
	CHECK_EQ(problem.Find("File")->AsString(), "Scripts/Counter.lua");
	CHECK_EQ(problem.Find("Line")->AsInteger(), 11);
	CHECK_EQ(problem.Find("Function")->AsString(), "Update");
	CHECK_EQ(problem.Find("Entity")->AsString(), tree);
	CHECK_EQ(problem.Find("Step")->AsInteger(), 6);

	// What it had counted is still there, and the scene is as it was.
	Run("Script.Replace", R"({"Script": "Scripts/Counter.lua", "Old": "self.Stride", "New": "100"})");
	Run("Play.Step");
	CHECK_EQ(RunLine("self.Count", tree).AsReal(), 115);
	CHECK(Run("Script.Problems").Find("Problems")->AsArray().empty());
	CHECK(Has(FailureOf("Script.SetValues",
				  With(R"({"Entities": [$1], "Script": "Scripts/Counter.lua", "Values": {"Start": 3}})", {tree})),
		"Play.Stop"));
	CHECK(Has(FailureOf("Script.Run", R"({"Text": "self.Count"})"), "run.lua:1"));
	Run("Play.Stop");
	Run("Edit.Undo");
	Run("Edit.Undo");
	CHECK_EQ(FileText("Scripts/Counter.lua"), s_Counter);
}

TEST_CASE_FIXTURE(ScriptFixture, "A file that another program saves reaches the game")
{
	Make("Scripts/Counter.lua", s_Counter);
	const std::string tree = Create("Tree");
	Run("Script.Attach", With(R"({"Entities": [$1], "Script": "Scripts/Counter.lua"})", {tree}));
	Run("Play.Start", R"({"Paused": true})");
	Run("Play.Step");
	std::string text = s_Counter;
	text.replace(text.find("+ 1"), 3, "+ 50");
	REQUIRE(WriteTextFile(Temporary / "Game/Scripts/Counter.lua", text));
	std::this_thread::sleep_for(std::chrono::milliseconds(150));
	Editor->Poll();
	Run("Play.Step");
	CHECK_EQ(RunLine("self.Count", tree).AsReal(), 52);
}

TEST_CASE_FIXTURE(ScriptFixture, "The same seed gives the same game, and a game can end itself")
{
	Make("Scripts/Dice.lua", R"(
local Dice = {}
function Dice:Update()
	self.Sum = (self.Sum or 0) + math.random(1, 1000000)
	if Game.Step() == 20 then Game.Quit() end
end
return Dice)");
	const std::string tree = Create("Tree");
	Run("Script.Attach", With(R"({"Entities": [$1], "Script": "Scripts/Dice.lua"})", {tree}));
	const auto play = [&](const char* arguments)
	{
		Run("Play.Start", arguments);
		Run("Play.Step", R"({"Frames": 10})");
		const int64_t sum = RunLine("self.Sum", tree).AsInteger();
		Run("Play.Stop");
		return sum;
	};
	const int64_t first = play(R"({"Paused": true})");
	CHECK_EQ(play(R"({"Paused": true, "Seed": 1})"), first);
	CHECK_NE(play(R"({"Paused": true, "Seed": 2})"), first);
	const int64_t second = play(R"({"Paused": true, "Seed": 0})");
	CHECK_NE(play(R"({"Paused": true, "Seed": 0})"), second);

	Run("Play.Start", R"({"Paused": true})");
	const Json step = Run("Play.Step", R"({"Frames": 100})");
	CHECK_EQ(step.Find("Step")->AsInteger(), 20);
	CHECK(step.Find("HasEnded")->AsBool());
	CHECK(Run("Play.Read").Find("HasEnded")->AsBool());
	CHECK(Has(FailureOf("Play.Step"), "has ended itself"));
	Run("Play.Stop");
	Run("Play.Start"); // In the window it is closed then.
	for (int i = 0; i < 30 && Editor->Game(); i++)
		Editor->Advance(1.0f / 60);
	CHECK_FALSE(Editor->Game());
}

TEST_CASE_FIXTURE(
	ScriptFixture, "A script goes to another scene of the project and back to one that was never saved so")
{
	Make("Scripts/Door.lua", R"(
local Door = {}
Door.Values = { {"To", ""} }
function Door:Update()
	if Input.WasPressed("Jump") then World.Load(self.To) end
end
return Door)");
	const std::string house = Create("House");
	Run("Script.Attach",
		With(R"({"Entities": [$1], "Script": "Scripts/Door.lua", "Values": {"To": "Garden.scene"}})", {house}));
	Run("Scene.Save", R"({"Path": "House.scene"})");
	Run("Scene.New");
	const std::string garden = Create("Garden");
	Run("Script.Attach",
		With(R"({"Entities": [$1], "Script": "Scripts/Door.lua", "Values": {"To": "House.scene"}})", {garden}));
	Run("Scene.Save", R"({"Path": "Garden.scene"})");
	Create("Not saved yet");

	Run("Project.Set", R"({"Values": {"Input.Actions": [{"Name": "Jump", "Kind": "Button",
		"Bindings": [{"Control": "Space"}]}]}})");
	Run("Play.Start", R"({"Paused": true})");
	const auto open = [&]
	{
		Run("Play.Press", R"({"Controls": [{"Control": "Space", "Value": 1}]})");
		Run("Play.Step");
		Run("Play.Press", R"({"Controls": [{"Control": "Space", "Value": 0}]})");
		Run("Play.Step");
		CHECK(Run("Script.Problems").Find("Problems")->AsArray().empty());
		return Run("Play.Read").Find("Scene")->AsString();
	};
	CHECK_EQ(open(), "House.scene");
	CHECK(RunLine("World.Find('House') ~= nil and World.Find('Garden') == nil").AsBool());
	CHECK_EQ(open(), "Garden.scene");
	CHECK(RunLine("World.Find('Not saved yet') ~= nil").AsBool()); // As it is in the editor.
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("The reference tells what there is")
{
	ComponentRegistry components;
	AddEngineComponents(components);
	const std::string text = WriteApiReference(components);
	const std::filesystem::path place = PathFromUtf8(TESTS_FOLDER).parent_path() / "docs/LUA_API.md";
	const Result<std::string> there = ReadTextFile(place);
	if (there && *there == text)
		return;
	REQUIRE(WriteTextFile(PathFromUtf8(TESTS_FOLDER) / "Output/LUA_API.md", text));
	FAIL("docs/LUA_API.md is not up to date. The new one is tests/Output/LUA_API.md: read it, then copy it there");
}

TEST_CASE("Everything that scripts can call says what it does, and each name is told once")
{
	std::set<std::string> known;
	for (const ApiEntry& entry : GetScriptApi().Entries)
	{
		INFO(SignatureOf(entry));
		CHECK(known.insert(entry.Owner + "." + entry.Name).second);
		CHECK_FALSE(entry.Note.empty());
		CHECK_FALSE(entry.Note.ends_with(' '));
	}
	const Json overview = DescribeApi("", {});
	CHECK(overview.Find("Input"));
	CHECK(overview.Find("Every Entity"));
	const Json rays = DescribeApi("castray", {});
	REQUIRE_EQ(rays.Find("Found")->AsArray().size(), 1);
	CHECK(rays.Find("Tables")->AsObject().size() >= 2); // What it takes and what it gives.
}

TEST_CASE_FIXTURE(ScriptFixture, "The hints for text editors are right in themselves")
{
	const Json first = Run("Script.WriteHints");
	CHECK(first.Find("HasChanged")->AsBool());
	CHECK_FALSE(Run("Script.WriteHints").Find("HasChanged")->AsBool());
	const std::string text = FileText(".lua-api/engine.lua");
	CHECK_FALSE(Has(text, "\r"));
	// It has to be Lua that can be read, but nothing of it is ever run.
	CHECK_EQ(Message(Run("Script.Check",
				 WriteJson(Json::MakeObject({{"Text", "return { All = function()\n" + text + "\nend }"}})))),
		"no problem");

	// Whatever is named as a type is one.
	std::set<std::string> known{"number", "integer", "string", "boolean", "table", "function", "any", "nil", "List"};
	std::vector<std::pair<std::string, std::string>> used;
	for (size_t at = 0; at < text.size();)
	{
		const size_t end = std::min(text.find('\n', at), text.size());
		const std::string line = text.substr(at, end - at);
		at = end + 1;
		const auto word = [&](size_t from) { return line.substr(from, line.find_first_of(" :", from) - from); };
		if (line.starts_with("---@class "))
			known.insert(word(10));
		size_t from = std::string::npos;
		if (line.starts_with("---@param ") || line.starts_with("---@field "))
			from = line.find(' ', 10) + 1;
		else if (line.starts_with("---@return "))
			from = 11;
		if (from == std::string::npos)
			continue;
		std::string types =
			line.substr(from, line.starts_with("---@return ") ? std::string::npos : line.find(' ', from) - from);
		while (!types.empty())
		{
			const size_t bar = std::min(types.find('|'), types.size());
			std::string type = types.substr(0, bar);
			types.erase(0, bar + 1);
			while (type.ends_with("[]"))
				type.resize(type.size() - 2);
			if (!type.starts_with('"'))
				used.emplace_back(type, line);
		}
	}
	CHECK_GT(used.size(), 300);
	for (const auto& [type, line] : used)
	{
		INFO(line);
		CHECK_MESSAGE(known.contains(type), type);
	}

	// What somebody has set up stays.
	REQUIRE(WriteTextFile(Temporary / "Game/.luarc.json", "{}"));
	Run("Script.WriteHints");
	CHECK_EQ(FileText(".luarc.json"), "{}");
}

TEST_SUITE_END();
