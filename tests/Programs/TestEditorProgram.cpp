// The editor as a program of its own, used from outside as an agent uses it.
#include "Editor/Automation/JsonRpc.h"
#include "Engine/Core/File.h"
#include "Engine/Game/EngineTypes.h"
#include "Engine/World/Scene.h"
#include "Engine/World/Transform.h"
#include "Programs/ChildProcess.h"
#include "TemporaryFolder.h"
#include "Unit/SoundMaker.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <format>
#include <thread>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct ProgramFixture
{
	ProgramFixture()
	{
		// The programs started from here inherit it, so that they leave the user's own folder alone.
		_wputenv_s(L"ENGINE_USER_FOLDER", (Folder / "User").c_str());
	}
	~ProgramFixture() { _wputenv_s(L"ENGINE_USER_FOLDER", L""); }
	size_t CountRunning() const
	{
		std::error_code code;
		const std::filesystem::directory_iterator files(Folder / "User/Running", code);
		return code ? 0 : static_cast<size_t>(std::distance(begin(files), end(files)));
	}

	Tests::TemporaryFolder Folder;
};

// Talks to an MCP server as an agent's program does.
class Agent
{
public:
	Agent(const std::vector<std::string>& options, bool isModern)
		: m_Program(EDITOR_PROGRAM, options),
		  m_IsModern(isModern)
	{
		if (isModern)
			return;
		const Json hello = Ask("initialize",
			*ReadJson(
				R"({"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"Test","version":"1"}})"));
		CHECK_EQ(hello.Find("result")->Find("protocolVersion")->AsString(), "2025-11-25");
		m_Program.WriteLine(R"({"jsonrpc":"2.0","method":"notifications/initialized"})");
	}

	Json Ask(const std::string& method, Json parameters = Json::MakeObject())
	{
		if (m_IsModern)
			parameters.Set("_meta", *ReadJson(R"({"io.modelcontextprotocol/protocolVersion":"2026-07-28",)"
											  R"("io.modelcontextprotocol/clientCapabilities":{}})"));
		m_Program.WriteLine(WriteJson(
			Json::MakeObject({{"jsonrpc", "2.0"}, {"id", ++m_LastId}, {"method", method}, {"params", parameters}}),
			JsonStyle::Compact));
		const std::string line = m_Program.ReadLine();
		const Result<Json> answer = ReadJson(line);
		REQUIRE_MESSAGE(answer.IsOk(), "'", line, "' is no answer to ", method);
		CHECK_EQ(answer->Find("id")->AsInteger(), m_LastId);
		return *answer;
	}
	// What a tool answers, or the text of its failure.
	Json Use(const std::string& tool, std::string_view arguments = "{}")
	{
		const Result<Json> read = ReadJson(arguments);
		REQUIRE_MESSAGE(read.IsOk(), read.GetError().Describe());
		const Json answer = Ask("tools/call", Json::MakeObject({{"name", tool}, {"arguments", *read}}));
		const Json* result = answer.Find("result");
		REQUIRE_MESSAGE(result, WriteJson(answer));
		const std::string& text = result->Find("content")->AsArray()[0].Find("text")->AsString();
		if (result->Find("isError")->AsBool())
			return text;
		return *ReadJson(text);
	}
	std::string Create(std::string_view name, std::string_view parent = "null", std::string_view transform = "{}")
	{
		const std::string arguments =
			std::format(R"({{"Name":"{}","Parent":{},"Components":{{"Transform":{}}}}})", name, parent, transform);
		return "\"" + Use("Entity_Create", arguments).Find("Entity")->AsString() + "\"";
	}
	Tests::ChildProcess& Program() { return m_Program; }

private:
	Tests::ChildProcess m_Program;
	bool m_IsModern;
	int m_LastId = 0;
};

std::string Quote(const std::filesystem::path& path)
{
	return WriteJson(PathToUtf8(path), JsonStyle::Compact);
}

} // namespace

TEST_SUITE_BEGIN("Programs");

TEST_CASE_FIXTURE(ProgramFixture, "An agent builds, saves and inspects a scene through MCP, without a window")
{
	const std::filesystem::path game = Folder / PathFromUtf8("Größter Turm");
	std::string tower;
	{
		Agent agent({"--mcp"}, false);
		CHECK_GE(agent.Ask("tools/list").Find("result")->Find("tools")->AsArray().size(), 30);
		CHECK(agent.Use("Editor_State").Find("Project")->IsNull());
		agent.Use("Project_Create", std::format(R"({{"Folder":{}}})", Quote(game)));

		// It learns what is valid and builds.
		const Json types = agent.Use("Component_Types", R"({"Names":["Transform"]})");
		CHECK(types.Find("Types")->AsArray()[0].Find("Schema")->Find("properties")->Find("Rotation"));
		agent.Use("Edit_BeginGroup", R"({"Label":"Build the tower"})");
		tower = agent.Create("Tower", "null", R"({"Position":[0,0,-10],"Rotation":[0,90,0]})");
		for (int floor = 0; floor < 5; floor++)
			agent.Create(std::format("Floor {}", floor), tower, std::format(R"({{"Position":[1,{},0]}})", floor * 3));
		agent.Use("Edit_EndGroup");
		CHECK_EQ(agent.Use("Entity_Find", R"({"Name":"Floor*"})").Find("Count")->AsInteger(), 5);
		CHECK_EQ(agent.Use("Edit_Undo").Find("Label")->AsString(), "Build the tower");
		CHECK_EQ(agent.Use("Entity_Find").Find("Count")->AsInteger(), 0);
		agent.Use("Edit_Redo");

		// It makes a mistake, reads what was wrong, and does it right.
		const Json refused = agent.Use("Component_Set",
			std::format(R"({{"Entities":[{}],"Component":"Transfrom","Values":{{"Scale.y":2}}}})", tower));
		REQUIRE(refused.IsString());
		CHECK(refused.AsString().find("Did you mean 'Transform'?") != std::string::npos);
		agent.Use("Component_Set",
			std::format(R"({{"Entities":[{}],"Component":"Transform","Values":{{"Scale.y":2}}}})", tower));

		CHECK(agent.Use("Scene_Save").IsString()); // It has no file yet.
		CHECK_EQ(
			agent.Use("Scene_Save", R"({"Path":"Scenes/Main.scene"})").Find("Path")->AsString(), "Scenes/Main.scene");
		agent.Use("Project_Set",
			R"({"Values":{"StartScene":"Scenes/Main.scene","Input.Actions":[{"Name":"Jump","Bindings":[{"Control":"X"}]}]}})");
		agent.Use("Project_Save");

		// It plays, exactly as many frames as it wants.
		agent.Use("Play_Start", R"({"Paused":true})");
		agent.Use("Play_Press", R"({"Controls":[{"Control":"X"}]})");
		CHECK_EQ(agent.Use("Play_Step", R"({"Frames":90})").Find("Step")->AsInteger(), 90);
		const Json played = agent.Use("Play_Read");
		CHECK_EQ(played.Find("Seconds")->AsReal(), 1.5);
		CHECK(played.Find("Actions")->Find("Jump")->Find("IsDown")->AsBool());
		agent.Use("Play_Stop");
		CHECK_FALSE(agent.Use("Editor_State").Find("Scene")->Find("IsModified")->AsBool());

		agent.Program().CloseInput();
		CHECK_EQ(agent.Program().ReadLine(), "");
		CHECK_EQ(agent.Program().WaitForEnd(), 0);
	}

	// Another one, later, speaks the newer kind of MCP and finds what was built.
	{
		Agent agent({"--mcp", "--project", PathToUtf8(game)}, true);
		CHECK_EQ(agent.Use("Project_Read").Find("Settings")->Find("Name")->AsString(), "Größter Turm");
		CHECK_EQ(agent.Use("Entity_Find", std::format(R"({{"Below":{}}})", tower)).Find("Count")->AsInteger(), 5);
		const Json floors = agent.Use("Entity_Find", R"({"Name":"Floor 4"})");
		const std::string floor = floors.Find("Entities")->AsArray()[0].Find("Entity")->AsString();
		const Json read = agent.Use("Entity_Read", std::format(R"({{"Entities":["{}"]}})", floor));
		const Json& position = *read.Find("Entities")->AsArray()[0].Find("InWorld")->Find("Position");
		CHECK_EQ(position.AsArray()[1].AsReal(), doctest::Approx(24)); // 12 m, in a tower twice as high.
		CHECK_EQ(position.AsArray()[2].AsReal(), doctest::Approx(-11));
		agent.Use("Editor_Quit");
		CHECK_EQ(agent.Program().WaitForEnd(), 0);
	}
	CHECK_EQ(CountRunning(), 0);

	// And the file is what a game would load.
	ComponentRegistry components;
	AddEngineComponents(components);
	const Result<LoadedScene> scene = LoadSceneFile(game / "Scenes/Main.scene", components);
	REQUIRE_MESSAGE(scene.IsOk(), scene.GetError().Describe());
	CHECK(scene->Problems.empty());
	CHECK_EQ(scene->Content->Count(), 6);
}

TEST_CASE_FIXTURE(ProgramFixture, "An agent makes a scene with sounds and learns what it sounds like, in silence")
{
	const std::filesystem::path game = Folder / "Hall";
	for (const bool isAsked : {false, true})
	{
		CAPTURE(isAsked);
		Agent agent(isAsked ? std::vector<std::string>{"--mcp", "--sound"} : std::vector<std::string>{"--mcp"}, true);
		if (!isAsked)
		{
			agent.Use("Project_Create", std::format(R"({{"Folder":{}}})", Quote(game)));
			REQUIRE(WriteFile(game / "Bell.wav", Tests::MakeWav(Tests::Tone(500, 48000))));
			agent.Use("Asset_Refresh");
		}
		else
			agent.Use("Project_Open", std::format(R"({{"Folder":{}}})", Quote(game)));
		const Json listed = agent.Use("Asset_List", R"({"Kind":"Sound"})");
		const std::string bell = listed.Find("Assets")->AsArray()[0].Find("Asset")->AsString();
		const std::string play = std::format(R"({{"Sound":"{}"}})", bell);
		if (!isAsked)
		{
			agent.Use(
				"Entity_Create", std::format(R"({{"Name":"Bell","Components":{{"Transform":{{"Position":[3,0,0]}},)"
											 R"("SoundSource":{{"Sound":"{}"}}}}}})",
									 bell));
			agent.Use("Entity_Create", R"({"Name":"Eyes","Components":{"Transform":{},"Camera":{}}})");
			const Json check = agent.Use("Sound_Check", R"({"Seconds":2,"Window":1})");
			const Json::Array& levels = check.Find("Levels")->AsArray();
			REQUIRE_EQ(levels.size(), 2);
			CHECK_GT(levels[0].Find("Right")->AsReal(), levels[0].Find("Left")->AsReal() + 6);
			CHECK_LT(levels[1].Find("Right")->AsReal(), -40); // It is over.
			CHECK_EQ(check.Find("Sounds")->AsArray()[0].Find("Ends")->AsReal(), doctest::Approx(1).epsilon(0.02));
			CHECK(agent.Use("Sound_Play", play).AsString().find("--sound") != std::string::npos);
			CHECK_FALSE(agent.Use("Sound_Read").Find("Speakers")->Find("MayPlay")->AsBool());
		}
		else
		{
			// It would now, but no program that a test starts can.
			agent.Use("Sound_Play", play);
			std::string problem;
			for (int i = 0; i < 500 && problem.empty(); i++)
			{
				const Json read = agent.Use("Sound_Read");
				const Json& speakers = *read.Find("Speakers");
				CHECK(speakers.Find("MayPlay")->AsBool());
				CHECK_FALSE(speakers.Find("IsPlaying")->AsBool());
				if (!speakers.Find("Problem")->IsNull())
					problem = speakers.Find("Problem")->AsString();
				else
					std::this_thread::sleep_for(std::chrono::milliseconds(10));
			}
			CHECK(problem.find("ENGINE_NO_SOUND") != std::string::npos);
		}
		agent.Use("Editor_Quit", R"({"DiscardChanges":true})");
		CHECK_EQ(agent.Program().WaitForEnd(), 0);
	}
}

TEST_CASE_FIXTURE(ProgramFixture, "Several programs use one running editor")
{
	Tests::ChildProcess editor(EDITOR_PROGRAM, {"--headless"});
	const Result<Json> where = ReadJson(editor.ReadLine());
	REQUIRE_MESSAGE(where.IsOk(), where.GetError().Describe());
	const std::string url = where->Find("Url")->AsString();
	REQUIRE(url.starts_with("http://127.0.0.1:"));
	RpcClient client(static_cast<uint16_t>(std::stoi(url.substr(17))), where->Find("Token")->AsString());
	CHECK_EQ(CountRunning(), 1);

	{
		Agent agent({"--mcp", "--attach"}, true);
		agent.Create("Made by an agent");
		agent.Program().CloseInput();
		CHECK_EQ(agent.Program().WaitForEnd(), 0);
	}
	const Result<Json> found = client.Call("Entity.Find");
	REQUIRE_MESSAGE(found.IsOk(), found.GetError().Describe());
	CHECK_EQ(found->Find("Entities")->AsArray()[0].Find("Name")->AsString(), "Made by an agent");

	// Without a pause the game runs in real time.
	REQUIRE(client.Call("Play.Start").IsOk());
	int64_t steps = 0;
	const auto begin = std::chrono::steady_clock::now();
	while (steps < 30)
		steps = client.Call("Play.Read")->Find("Step")->AsInteger();
	const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
	CHECK_GT(seconds, 0.45);

	REQUIRE(client.Call("Editor.Quit", Json::MakeObject({{"DiscardChanges", true}})).IsOk());
	CHECK_EQ(editor.WaitForEnd(), 0);
	CHECK_EQ(CountRunning(), 0);
	CHECK_FALSE(client.Call("Editor.State").IsOk());
}

TEST_CASE_FIXTURE(ProgramFixture, "An editor that was killed is not taken for one that runs")
{
	{
		Tests::ChildProcess editor(EDITOR_PROGRAM, {"--headless"});
		CHECK(editor.ReadLine().find("Token") != std::string::npos);
		editor.Kill();
	}
	CHECK_EQ(CountRunning(), 1);
	Tests::ChildProcess attached(EDITOR_PROGRAM, {"--mcp", "--attach"});
	CHECK_EQ(attached.WaitForEnd(), 1);
	CHECK_EQ(CountRunning(), 0);
}

TEST_CASE_FIXTURE(ProgramFixture, "An MCP server ends when another program has its editor quit")
{
	Agent agent({"--mcp"}, true);
	agent.Use("Editor_State");
	Agent other({"--mcp", "--attach"}, true);
	other.Use("Editor_Quit");
	CHECK_EQ(other.Program().WaitForEnd(), 0);
	CHECK_EQ(agent.Program().WaitForEnd(), 0);
	CHECK_EQ(CountRunning(), 0);
}

TEST_SUITE_END();
