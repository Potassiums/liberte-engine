#include "Editor/Automation/McpServer.h"
#include "Editor/SessionFixture.h"

#include "Engine/Assets/Mesh.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"
#include "Engine/Interface/InterfaceComponents.h"
#include "Engine/Particles/ParticleSource.h"
#include "Engine/PluginApi/Key.h"
#include "Engine/Render/SpriteComponents.h"
#include "TemporaryFolder.h"
#include "Unit/SoundMaker.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <thread>

using namespace Engine;
using namespace Engine::Editor;
using Tests::TemporaryFolder;

TEST_SUITE_BEGIN("Plugins");

namespace
{

const std::string s_Buoys = "example.buoys", s_Faulty = "example.faulty";

bool Contains(const std::string& text, std::string_view part)
{
	return text.find(part) != std::string::npos;
}

// Which function of the plugin Faulty throws.
void SetFault(const char* place)
{
#ifdef _WIN32
	_putenv_s("FAULTY_PLUGIN", place);
#else
	setenv("FAULTY_PLUGIN", place, 1);
#endif
}

struct Folders
{
	TemporaryFolder Temporary;
	std::filesystem::path Project = Temporary / "Project", User = Temporary / "User";
};

struct PluginFixture : Folders, SessionFixture
{
	PluginFixture()
		: SessionFixture(MakeEngineSystems(), {.Places = {PathFromUtf8(TEST_PLUGINS)}, .User = User})
	{
		SetFault("");
		Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Project)}})));
	}
	~PluginFixture() { SetFault(""); }

	Json Use(const std::string& plugin, bool isUsed = true)
	{
		return Run("Plugin.Use", WriteJson(Json::MakeObject({{"Plugin", plugin}, {"IsUsed", isUsed}})));
	}
	Json Reload(const std::string& plugin)
	{
		return Run("Plugin.Reload", WriteJson(Json::MakeObject({{"Plugin", plugin}})));
	}
	PluginStatus StatusOf(const std::string& id) const
	{
		const std::vector<PluginStatus> all = Editor->Plugins().List();
		const auto found = std::ranges::find(all, id, &PluginStatus::Id);
		return found == all.end() ? PluginStatus() : *found;
	}
	bool IsActive(const std::string& id) const { return StatusOf(id).IsActive; }
	AssetId FindAsset(std::string_view kind, std::string_view name) const
	{
		for (const AssetEntry* entry : Editor->Assets().All())
			if (entry->Kind == kind && entry->Name == name)
				return entry->Id;
		return {};
	}
	// Until a line of the log since `after` contains the text.
	bool WaitForLog(uint64_t after, std::string_view text)
	{
		for (int i = 0; i < 500; i++)
		{
			Editor->Poll();
			for (const LogEntry& entry : Log::ReadAfter(after))
				if (Contains(entry.Message, text))
					return true;
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
		return false;
	}
	size_t CountCopies() const
	{
		std::error_code none;
		size_t count = 0;
		for (const auto& entry : std::filesystem::directory_iterator(User / "PluginModules", none))
			count += entry.is_directory();
		return count;
	}
};

void WriteManifest(const std::filesystem::path& folder, const std::string& content)
{
	REQUIRE(WriteTextFile(
		folder / "Plugin.json", R"({"format": 1, "kind": "Plugin", "version": 1, "plugin": {)" + content + "}}"));
}

// Of a component type in the text of a scene.
void SetVersion(std::string& scene, const std::string& type, const std::string& from, const std::string& to)
{
	const std::string before = "\"" + type + "\": " + from;
	const size_t at = scene.find(before);
	REQUIRE_NE(at, std::string::npos);
	scene.replace(at, before.size(), "\"" + type + "\": " + to);
}

} // namespace

TEST_CASE("A manifest says what is wrong with it")
{
	const TemporaryFolder folder;
	const auto problemOf = [&](const std::string& content)
	{
		WriteManifest(folder.Path(), content);
		const Result<PluginManifest> manifest = LoadPluginManifest(folder.Path());
		return manifest ? "none" : manifest.GetError().Describe();
	};
	const std::string rest = R"(, "Name": "A", "Version": "1.0", "EngineApi": "1.0", "Runtime": "A.Runtime")";
	CHECK_EQ(problemOf(R"("Id": "example.a-1")" + rest), "none");
	for (const char* id : {"example", "Example.a", ".a", "a.", "a..b", "a.1b", "a.b-", "a/b.c", "a.b c",
			 "example.much-too-long-to-be-part-of-every-name"})
		CHECK_MESSAGE(Contains(problemOf("\"Id\": \"" + std::string(id) + "\"" + rest), "is no id for a plugin"), id);
	CHECK(Contains(problemOf(R"("Id": "a.b", "Name": "A", "Version": "1.x", "EngineApi": "1.0", "Runtime": "A")"),
		"numbers with dots"));
	CHECK(Contains(problemOf(R"("Id": "a.b", "Name": "A", "Version": "1.0", "EngineApi": "1.0")"), "nothing to load"));
	CHECK(Contains(problemOf(R"("Id": "a.b", "Name": "A", "Version": "1.0", "EngineApi": "1.0", "Runtime": "../A")"),
		"not paths"));
	CHECK(Contains(problemOf(R"("Name": "A")"), "Id"));
	REQUIRE(WriteTextFile(folder / "Plugin.json", R"({"kind": "Project"})"));
	CHECK(Contains(LoadPluginManifest(folder.Path()).GetError().Describe(), "does not describe a plugin"));
}

TEST_CASE("Versions are compared number by number")
{
	CHECK_EQ(CompareVersions("1.10", "1.9"), 1);
	CHECK_EQ(CompareVersions("1.2", "1.2.0"), 0);
	CHECK_EQ(CompareVersions("0.9.9", "1.0"), -1);
	CHECK_EQ(MajorVersion("12.3"), 12);
}

TEST_CASE("Plugins are found in folders, the first of an id counts")
{
	const TemporaryFolder folder;
	const auto add = [&](const char* place, const char* id)
	{
		WriteManifest(folder / place,
			"\"Id\": \"" + std::string(id) + R"(", "Name": "A", "Version": "1.0", "EngineApi": "1.0", "Runtime": "A")");
	};
	add("One/B", "a.b");
	add("One/A", "a.a");
	add("Two", "a.a");
	add("Three", "a.c");
	REQUIRE(WriteTextFile(folder / "One/Broken/Plugin.json", "{"));
	REQUIRE(WriteTextFile(folder / "One/Else/Readme.md", "no plugin"));
	std::vector<Error> problems;
	const std::vector<FoundPlugin> found =
		FindPlugins({folder / "One", folder / "Two", folder / "Three", folder / "Three", folder / "Missing"}, problems);
	std::string ids;
	for (const FoundPlugin& plugin : found)
		ids += plugin.Manifest.Id + " ";
	CHECK_EQ(ids, "a.a a.b a.c ");
	REQUIRE_EQ(problems.size(), 2);
	CHECK(Contains(problems[0].Describe(), "Broken"));
	CHECK(Contains(problems[1].Describe(), "a.a is left out"));
}

TEST_CASE("A module that does not fit is refused before any of its C++ types is used")
{
	const PluginStamp good{
		sizeof(PluginStamp), s_PluginMagic, s_PluginApiMajor, s_PluginApiMinor, s_PluginBuild, ENGINE_PLUGIN_KEY};
	CHECK(CheckPluginStamp(&good));
	const auto problemOf = [&](auto change)
	{
		PluginStamp stamp = good;
		change(stamp);
		const Result<void> result = CheckPluginStamp(&stamp);
		return result ? "none" : result.GetError().Message;
	};
	CHECK(Contains(CheckPluginStamp(nullptr).GetError().Message, "no module of a plugin"));
	CHECK(Contains(problemOf([](PluginStamp& stamp) { stamp.StructSize++; }), "no module of a plugin"));
	CHECK(Contains(problemOf([](PluginStamp& stamp) { stamp.Magic = 1; }), "no module of a plugin"));
	CHECK(Contains(problemOf([](PluginStamp& stamp) { stamp.ApiMajor++; }), "version 2.0 of the interface"));
	CHECK(Contains(problemOf([](PluginStamp& stamp) { stamp.ApiMinor++; }), "version 1.1 of the interface"));
	CHECK(Contains(problemOf([](PluginStamp& stamp) { stamp.Build = "gcc 2"; }), "built with gcc 2"));
	CHECK(Contains(problemOf([](PluginStamp& stamp) { stamp.Key = "0"; }), "headers of another version"));
}

TEST_CASE_FIXTURE(PluginFixture, "A plugin from another compiler is refused and the project opens")
{
	const Json answer = Use("example.stranger");
	CHECK(Contains(WriteJson(answer), "built with another compiler"));
	CHECK_FALSE(IsActive("example.stranger"));
	CHECK(Contains(StatusOf("example.stranger").Problem, "built with another compiler"));
	CHECK(Contains(WriteJson(Run("Plugin.List")), "\"Failed\""));
	Run("Project.Save");
	CHECK(Contains(
		WriteJson(Run("Project.Open", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Project)}})))), "compiler"));
}

TEST_CASE_FIXTURE(PluginFixture, "A plugin adds one of everything")
{
	const uint64_t log = Log::LastNumber();
	CHECK_EQ(WriteJson(Use(s_Buoys), JsonStyle::Compact), "{}");
	REQUIRE(IsActive(s_Buoys));
	CHECK(WaitForLog(log, "hello"));
	CHECK(WaitForLog(log, "the sum is 5050"));

	// Commands, which use its components, the engine's and an asset from its provider.
	const Json row = Run("example.buoys/PlaceRow", R"({"Count": 2, "Distance": 3})");
	const std::string first = row.Find("Entities")->AsArray()[0].AsString();
	const std::string second = row.Find("Entities")->AsArray()[1].AsString();
	CHECK_EQ(Tree(), "Buoy 1 Buoy 2");
	CHECK_EQ(Get<Transform>(second).Position.x, 3);
	CHECK_EQ(Run("example.buoys/Count").Find("Count")->AsInteger(), 2);
	const Json made = Run("Asset.Create", R"({"Path": "Fast.wave"})");
	const std::string wave = made.Find("Asset")->AsString();
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Seconds": 1}})", {wave}));
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "example.buoys/Buoy", "Values": {"Height": 2, "Wave": $2}})",
			{second, wave}));
	CHECK(Contains(
		FailureOf("Component.Set",
			With(R"({"Entities": [$1], "Component": "example.buoys/Buoy", "Values": {"Height": 20}})", {first})),
		"10"));

	// The system: a quarter of a wave later one is on its crest, the other, whose wave is faster, down again.
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "SpriteRenderer"})", {first}));
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "TileMap"})", {first}));
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "Label"})", {first}));
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "ParticleSource"})", {first}));
	Run("Play.Start", R"({"Paused": true})");
	Run("Play.Step", R"({"Frames": 60})");
	const auto heightOf = [&](const std::string& id)
	{ return Editor->Shown().TryGet<Transform>(Editor->Shown().Find(*EntityId::Parse(id)))->Position.y; };
	CHECK_EQ(heightOf(first), doctest::Approx(0.5));
	CHECK_EQ(heightOf(second), doctest::Approx(0).epsilon(0.001));
	Run("Play.Step", R"({"Frames": 30})");
	const Entity flat = Editor->Shown().Find(*EntityId::Parse(first));
	CHECK(Editor->Shown().TryGet<SpriteRenderer>(flat)->IsFlippedX);
	const TileMap& marks = *Editor->Shown().TryGet<TileMap>(flat);
	CHECK_EQ(marks.At({1, 0}), 3);
	CHECK_EQ(marks.At({2, 0}), Tile::Nothing);
	CHECK_EQ(Editor->Shown().TryGet<Label>(flat)->Text, "0.4 waves");
	const ParticleSource& spray = *Editor->Shown().TryGet<ParticleSource>(flat);
	REQUIRE_EQ(spray.Parameters.size(), 1);
	CHECK_EQ(spray.Parameters[0].X, doctest::Approx(std::sqrt(0.5)));
	Run("Play.Stop");
	CHECK_EQ(Get<Transform>(first).Position.y, 0);

	// It asks what touches its buoys, and pushes that.
	const std::string thrown = Run("Entity.Create", R"({"Name": "Ball", "Components": {"Body": {},
		"Collider": {"Shape": "Sphere"}, "Transform": {"Position": [0, 2, 0]}}})")
								   .Find("Entity")
								   ->AsString();
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "Collider"})", {first}));
	Run("Play.Start", R"({"Paused": true})");
	const auto highestLater = [&]
	{
		float highest = 0;
		for (int i = 0; i < 20; i++)
		{
			Run("Play.Step", R"({"Frames": 3})");
			highest = i < 13 ? 0 : std::max(highest, heightOf(thrown)); // It has fallen by then.
		}
		return highest;
	};
	CHECK_GT(highestLater(), 1.5f);
	Run("Play.Stop");
	Run("Edit.Undo");
	Run("Play.Start", R"({"Paused": true})");
	CHECK_LT(highestLater(), 0.5f); // Nothing is solid under it.
	Run("Play.Stop");
	Run("Edit.Undo");

	// It is told which joint broke, and lets that buoy rise.
	const std::string torn = Run("Entity.Create", R"({"Name": "Torn", "Components": {"Body": {}, "Collider": {},
		"Joint": {"Kind": "Fixed", "BreakForce": 5}, "example.buoys/Buoy": {"Height": 0},
		"Transform": {"Position": [9, 5, 0]}}})")
								 .Find("Entity")
								 ->AsString();
	Run("Play.Start", R"({"Paused": true})");
	Run("Play.Step", R"({"Frames": 60})");
	CHECK_GT(heightOf(torn), 7);
	Run("Play.Stop");
	Run("Edit.Undo");

	// The provider, whose assets cannot be changed but copied by nobody else either.
	const AssetId cone = FindAsset("Mesh", "With 4 sides");
	REQUIRE(cone);
	CHECK_EQ(cone, ProvidedId(s_Buoys, "Cones", "Mesh", "4"));
	const Result<std::shared_ptr<const Mesh>> mesh = Editor->Assets().Load<Mesh>(cone);
	REQUIRE(mesh);
	CHECK_EQ((*mesh)->Indices.size(), 24);
	CHECK(Contains(FailureOf("Asset.Set", With(R"({"Asset": $1, "Values": {}})", {cone.ToText()})),
		"comes from example.buoys/Cones"));
	CHECK(Contains(FailureOf("Asset.Move", With(R"({"Asset": $1, "Path": "Cone.glb"})", {cone.ToText()})),
		"comes from example.buoys/Cones"));
	CHECK(Contains(WriteJson(Run("Asset.List", R"({"Kind": "Mesh"})")), "example.buoys/Cones"));

	// Settings.
	CHECK_FALSE(FindAsset("Mesh", "With 6 sides"));
	Run("Plugin.SetForProject", R"({"Plugin": "example.buoys", "Values": {"MostSides": 6}})");
	CHECK(FindAsset("Mesh", "With 6 sides"));
	Run("Edit.Undo");
	CHECK_FALSE(FindAsset("Mesh", "With 6 sides"));
	Run("Edit.Redo");
	CHECK(FindAsset("Mesh", "With 6 sides"));
	CHECK(Contains(
		FailureOf("Plugin.SetForProject", R"({"Plugin": "example.buoys", "Values": {"MostSides": 60}})"), "12"));
	const uint64_t before = Log::LastNumber();
	Run("Plugin.SetForUser", R"({"Plugin": "example.buoys", "Values": {"Greeting": "good day"}})");
	CHECK(WaitForLog(before, "now it is good day"));
	const Json about = Run("Plugin.Read", R"({"Plugin": "example.buoys"})");
	CHECK_EQ(WriteJson(*about.Find("Components"), JsonStyle::Compact), R"(["example.buoys/Buoy"])");
	CHECK_EQ(about.Find("Commands")->AsArray().size(), 3);
	CHECK_EQ(about.Find("ForProject")->Find("Values")->Find("MostSides")->AsInteger(), 6);
	CHECK_EQ(about.Find("ForUser")->Find("Values")->Find("Greeting")->AsString(), "good day");

	// All of it is there again in another session.
	Run("Scene.Save", R"({"Path": "Main.scene"})");
	Run("Project.Set", R"({"Values": {"StartScene": "Main.scene"}})");
	Run("Project.Save");
	const std::string text = Text();
	const uint64_t later = Log::LastNumber();
	CHECK(Run("Project.Open", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Project)}})))
			.Find("Problems")
			->AsArray()
			.empty());
	CHECK_EQ(Text(), text);
	CHECK(WaitForLog(later, "good day"));
	CHECK(FindAsset("Mesh", "With 6 sides"));
}

TEST_CASE_FIXTURE(PluginFixture, "A plugin brings a prefab, and its copies wait for it while it is away")
{
	Use(s_Buoys);
	const AssetId ring = FindAsset("Prefab", "Ring");
	REQUIRE(ring);
	const std::string copy =
		Run("Prefab.Place", With(R"({"Prefab": $1, "Name": "Left"})", {ring.ToText()})).Find("Entity")->AsString();
	CHECK_EQ(Tree(), "Left(Buoy Cone Cone Cone Cone)");
	const Entity buoy = Editor->Scene().ChildrenOf(Find(copy))[0];
	const std::string part = Editor->Scene().IdOf(buoy).ToText();
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "example.buoys/Buoy", "Values": {"Height": 3}})", {part}));
	const auto changes = [&]
	{
		return WriteJson(*Run("Prefab.Changes", With(R"({"Entity": $1})", {copy})).Find("Changes"), JsonStyle::Compact);
	};
	const std::string before = changes();
	CHECK(Contains(before, R"("Field":"Height","Value":3)"));
	Run("Scene.Save", R"({"Path": "Main.scene"})");
	const std::string text = Text();

	// It is of the plugin, so what is different can only be taken back.
	CHECK(Contains(FailureOf("Prefab.Apply", With(R"({"Entity": $1})", {copy})), "comes from example.buoys/Cones"));
	CHECK_EQ(changes(), before);

	// Whatever happens to the plugin, nothing is lost and nothing becomes another scene.
	Use(s_Buoys, false);
	CHECK_EQ(Tree(), "Left");
	CHECK_EQ(Text(), text);
	Run("Scene.Save");
	Run("Edit.Undo");
	CHECK_EQ(Tree(), "Left(Buoy Cone Cone Cone Cone)");
	CHECK_EQ(changes(), before);
	Reload(s_Buoys);
	CHECK_EQ(changes(), before);
	CHECK_EQ(Text(), text);
	Run("Scene.Open", R"({"Path": "Main.scene"})");
	CHECK_EQ(changes(), before);

	// What it brings can be made one's own.
	Run("Prefab.Unpack", With(R"({"Entity": $1})", {copy}));
	Run("Prefab.Create", With(R"({"Entity": $1, "Path": "Ring.prefab"})", {copy}));
	Run("Prefab.Revert", With(R"({"Entity": $1})", {copy}));
	CHECK_EQ(changes(), "[]");
	CHECK(std::filesystem::exists(Project / "Ring.prefab"));
}

TEST_CASE_FIXTURE(PluginFixture, "What was unpacked stays so when nobody knows any more what the prefab had")
{
	const std::string lamp = Create("Lamp");
	Create("Bulb", lamp);
	Run("Prefab.Create", With(R"({"Entity": $1, "Path": "Lamp.prefab"})", {lamp}));
	Run("Prefab.Unpack", With(R"({"Entity": $1})", {lamp}));
	const std::string unpacked = Text();
	Use(s_Buoys);
	std::filesystem::rename(Project / "Lamp.prefab", Folders::Temporary / "Away");
	Run("Asset.Refresh");
	Run("Edit.Undo"); // The plugin goes, and what is known of prefabs with it.
	const uint64_t before = Log::LastNumber();
	Run("Edit.Undo");
	CHECK_EQ(Tree(), "Lamp(Bulb)");
	CHECK_EQ(Text(), unpacked);
	CHECK(WaitForLog(before, "\"Lamp\" cannot be a copy of its prefab again"));
	std::filesystem::rename(Folders::Temporary / "Away", Project / "Lamp.prefab");
	Run("Asset.Refresh");
	CHECK_EQ(Text(), unpacked);
	Run("Edit.Redo");
	CHECK_EQ(Text(), unpacked);
	Run("Edit.Undo");
	CHECK(Editor->Scene().LinkOf(Find(lamp)));
	CHECK_EQ(Tree(), "Lamp(Bulb)");
}

TEST_CASE_FIXTURE(PluginFixture, "Scripts call what a plugin has for them")
{
	// Whoever writes one before the plugin is there is told so, and not any more once it is.
	REQUIRE(WriteTextFile(Project / "Lifter.lua", R"(
local Buoys = Plugins["example.buoys"]
local Lifter = {}
Lifter.Values = { {"Height", 2} }
function Lifter:Create()
	local before = self.Entity.Transform.Position.y
	local lifted = Buoys.Raise{ Which = self.Entity, Height = self.Height }
	Shared.IsThere = lifted.Position.y == self.Entity.Transform.Position.y
	Shared.IsHigher = math.abs(lifted.Position.y - before - 2) < 1e-4
	Shared.Swing = lifted.Swing
end
function Lifter:FixedUpdate() self.Entity["example.buoys/Buoy"].Height = 0 end
return Lifter)"));
	Run("Asset.Refresh");
	CHECK(Contains(WriteJson(Run("Script.Check", R"({"Script": "Lifter.lua"})")), "Plugins has no 'example.buoys'"));
	Use(s_Buoys);
	CHECK_FALSE(Contains(WriteJson(Run("Script.Check", R"({"Script": "Lifter.lua"})")), "Plugins has no"));
	CHECK_EQ(WriteJson(*Run("Plugin.Read", R"({"Plugin": "example.buoys"})").Find("ForScripts"), JsonStyle::Compact),
		R"(["Raise"])");

	const Json row = Run("example.buoys/PlaceRow", R"({"Count": 1})");
	const std::string buoy = row.Find("Entities")->AsArray()[0].AsString();
	Run("Script.Attach", With(R"({"Entities": [$1], "Script": "Lifter.lua"})", {buoy}));
	Run("Play.Start", R"({"Paused": true})");
	Run("Play.Step", R"({"Frames": 1})");
	const auto ask = [&](const std::string& line)
	{ return WriteJson(Run("Script.Run", WriteJson(Json::MakeObject({{"Text", line}}))), JsonStyle::Compact); };
	CHECK_EQ(ask("return { Shared.IsThere, Shared.IsHigher, Shared.Swing }"), R"({"Value":[true,true,0.5]})");
	CHECK(Contains(FailureOf("Script.Run", R"json({"Text": "Plugins['example.buoys'].Raise()"})json"),
		"Raise: Which has to be an entity with a Buoy"));
	Run("Play.Stop");

	// People and agents are told of it.
	const std::string found = WriteJson(Run("Script.Api", R"({"Find": "raise"})"));
	CHECK(Contains(found, R"(Plugins[\"example.buoys\"].Raise{ Which: Entity, Height: number }: Lifted)"));
	CHECK(Contains(found, "An entity with a Buoy"));
	Run("Script.WriteHints");
	const std::string hints = *ReadTextFile(Project / ".lua-api/engine.lua");
	CHECK(Contains(hints, "---@param arguments? Lift\n---@return Lifted\n"
						  "Plugins[\"example.buoys\"].Raise = function(arguments) end"));

	Use(s_Buoys, false);
	CHECK(Contains(WriteJson(Run("Script.Check", R"({"Script": "Lifter.lua"})")), "Plugins has no 'example.buoys'"));
	CHECK_FALSE(Contains(WriteJson(Run("Script.Api")), "Raise"));
}

TEST_CASE_FIXTURE(PluginFixture, "A plugin plays sounds, and asks whether they are over")
{
	Use(s_Buoys);
	REQUIRE(WriteFile(Project / "Splash.wav", Tests::MakeWav(Tests::Tone(300, 24000)))); // Half a second.
	Run("Asset.Refresh");
	const std::string buoy = Run("example.buoys/PlaceRow", R"({"Count": 1})").Find("Entities")->AsArray()[0].AsString();
	Run("Component.Set", With(R"({"Entities": [$1], "Component": "example.buoys/Buoy", "Values": {"Splash": $2}})",
							 {buoy, FindAsset("Sound", "Splash").ToText()}));
	Run("Play.Start", R"({"Paused": true})");
	const auto secondsAfter = [&](int frames)
	{
		Run("Play.Step", WriteJson(Json::MakeObject({{"Frames", frames}})));
		const Json read = Run("Sound.Read");
		const Json::Array& playing = read.Find("Playing")->AsArray();
		REQUIRE_EQ(playing.size(), 1); // One at a time.
		CHECK_EQ(playing[0].Find("Name")->AsString(), "Splash");
		CHECK_EQ(playing[0].Find("Position")->AsArray()[1].AsReal(),
			doctest::Approx(
				Editor->Shown().TryGet<Transform>(Editor->Shown().Find(*EntityId::Parse(buoy)))->Position.y));
		return playing[0].Find("Seconds")->AsReal();
	};
	CHECK_EQ(secondsAfter(15), doctest::Approx(0.25));
	CHECK_LT(secondsAfter(20), 0.2); // Begun again.
	Run("Play.Stop");
	const Json check = Run("Sound.Check", R"({"Seconds": 1.4})");
	CHECK_EQ(check.Find("Count")->AsInteger(), 3);
	CHECK(check.Find("Sounds")->AsArray()[0].Find("Entity")->IsNull());
}

TEST_CASE_FIXTURE(PluginFixture, "What a plugin's command does is one step, whichever way it does it")
{
	Use(s_Buoys);
	const std::string empty = Text();
	Run("example.buoys/PlaceRow");
	Run("example.buoys/PlaceTwice");
	CHECK_EQ(Editor->Scene().Count(), 9);
	Run("Edit.Undo");
	CHECK_EQ(Editor->Scene().Count(), 3);
	Run("Edit.Undo");
	CHECK_EQ(Text(), empty);
	CHECK(Contains(FailureOf("example.buoys/PlaceRow", R"({"Parent": "00000000000000aa"})"), "no entity"));
	CHECK(Contains(FailureOf("example.buoys/PlaceRow", R"({"Count": 0})"), "example.buoys/PlaceRow"));
}

TEST_CASE_FIXTURE(PluginFixture, "Without a plugin its data is kept and saved as it was")
{
	Use(s_Buoys);
	Run("example.buoys/PlaceRow", R"({"Count": 2})");
	Run("Scene.Save", R"({"Path": "Main.scene"})");
	const Result<std::string> saved = ReadTextFile(Project / "Main.scene");
	REQUIRE(saved);

	Use(s_Buoys, false);
	CHECK_FALSE(IsActive(s_Buoys));
	CHECK_FALSE(Editor->Commands().Find("example.buoys/PlaceRow"));
	CHECK_FALSE(Components.Find("example.buoys/Buoy"));
	CHECK_FALSE(FindAsset("Mesh", "With 4 sides"));
	Run("Scene.Save");
	CHECK_EQ(*ReadTextFile(Project / "Main.scene"), *saved);
	Run("Scene.Open", R"({"Path": "Main.scene"})");
	Run("Scene.Save");
	CHECK_EQ(*ReadTextFile(Project / "Main.scene"), *saved);

	// What an older version wrote is brought up to date once the plugin is back.
	std::string old = *saved;
	for (size_t at; (at = old.find("\"Height\"")) != std::string::npos;)
		old.replace(at, 8, "\"Amplitude\"");
	SetVersion(old, "example.buoys/Buoy", "2", "1");
	REQUIRE(WriteTextFile(Project / "Main.scene", old));
	Run("Scene.Open", R"({"Path": "Main.scene"})");
	CHECK_EQ(WriteJson(Use(s_Buoys), JsonStyle::Compact), "{}");
	CHECK_EQ(Run("example.buoys/Count").Find("Count")->AsInteger(), 2);
	Run("Scene.Save");
	CHECK_EQ(*ReadTextFile(Project / "Main.scene"), *saved);
}

TEST_CASE_FIXTURE(PluginFixture, "The history works across the coming and going of a plugin")
{
	Use(s_Buoys);
	Run("example.buoys/PlaceRow", R"({"Count": 1})");
	const std::string text = Text();
	Use(s_Buoys, false);
	const std::string kept = Text();
	CHECK_EQ(kept, text);
	Run("Edit.Undo"); // Of doing without it.
	CHECK(IsActive(s_Buoys));
	Run("Edit.Undo"); // Of the row.
	Run("Edit.Undo"); // Of using it.
	CHECK_FALSE(IsActive(s_Buoys));
	CHECK_EQ(Editor->Scene().Count(), 0);
	for (int i = 0; i < 3; i++)
		Run("Edit.Redo");
	CHECK_FALSE(IsActive(s_Buoys));
	CHECK_EQ(Text(), text);
	Run("Edit.Undo");
	CHECK_EQ(Run("example.buoys/Count").Find("Count")->AsInteger(), 1);
}

TEST_CASE_FIXTURE(PluginFixture, "A plugin cannot pull away what is running")
{
	Use(s_Faulty);
	// Its edits ask for other commands in the middle of their work.
	CHECK(Contains(FailureOf("example.faulty/RunInside"), "in the middle of another edit"));
	// One that takes itself out goes when its code is no longer needed.
	Run("example.faulty/Leave");
	Editor->Poll();
	CHECK_FALSE(IsActive(s_Faulty));
	CHECK_FALSE(Editor->Commands().Find("example.faulty/Leave"));
	Run("Edit.Undo");
	CHECK(IsActive(s_Faulty));

	SetFault("StopInStep"); // Its system asks for the end of the game.
	const uint64_t log = Log::LastNumber();
	Run("Play.Start", R"({"Paused": true})");
	Run("Play.Step", R"({"Frames": 2})");
	CHECK(WaitForLog(log, "in the middle of a game's step"));
	Run("Play.Stop");
}

TEST_CASE_FIXTURE(PluginFixture, "A plugin that needs another brings it and holds it")
{
	CHECK_EQ(WriteJson(Use(s_Faulty), JsonStyle::Compact), "{}");
	CHECK(IsActive(s_Buoys));
	CHECK(IsActive(s_Faulty));
	CHECK(Contains(
		FailureOf("Plugin.Use", R"({"Plugin": "example.buoys", "IsUsed": false})"), "is needed by example.faulty"));
	CHECK(Contains(FailureOf("Plugin.Use", R"({"Plugin": "example.none"})"), "example.buoys, example.faulty"));

	// Even when somebody writes the file by hand.
	Run("Project.Set", R"({"Values": {"Plugins": [{"Id": "example.faulty", "Version": "0.3"}]}})");
	CHECK_FALSE(IsActive(s_Faulty));
	CHECK(Contains(StatusOf(s_Faulty).Problem, "the project does not use example.buoys"));
	CHECK(Contains(FailureOf("Project.Set",
					   R"({"Values": {"Plugins": [{"Id": "a.b", "Version": "1"}, {"Id": "a.b", "Version": "1"}]}})"),
		"twice"));

	// Reloading the one below takes the upper one with it and brings it back.
	Use(s_Buoys);
	CHECK(IsActive(s_Faulty));
	CHECK(Reload(s_Buoys).Find("Problems")->AsArray().empty());
	CHECK(IsActive(s_Buoys));
	CHECK(IsActive(s_Faulty));
}

TEST_CASE_FIXTURE(PluginFixture, "Requirements that cannot be met are explained")
{
	const auto add = [&](const std::string& id, const std::string& version, const std::string& requires_)
	{
		std::filesystem::create_directories(Project / "Plugins");
		std::filesystem::copy(PathFromUtf8(TEST_PLUGINS) / "Example", Project / "Plugins" / id,
			std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing);
		WriteManifest(Project / "Plugins" / id,
			"\"Id\": \"" + id + "\", \"Version\": \"" + version +
				R"(", "Name": "A", "EngineApi": "1.0", "Runtime": "Example.Runtime", "Requires": [)" + requires_ + "]");
	};
	add("a.old", "1.0", R"({"Id": "example.buoys", "Version": "1.3"})");
	add("a.next", "1.0", R"({"Id": "example.buoys", "Version": "2.0"})");
	add("a.round", "1.0", R"({"Id": "a.trip", "Version": "1.0"})");
	add("a.trip", "1.0", R"({"Id": "a.round", "Version": "1.0"})");
	add("a.lonely", "1.0", R"({"Id": "a.missing", "Version": "1.0"})");
	CHECK(Contains(WriteJson(Use("a.old")), "it needs version 1.3 of example.buoys"));
	CHECK(Contains(WriteJson(Use("a.next")), "it needs version 2.0 of example.buoys"));
	CHECK(Contains(WriteJson(Use("a.round")), "in a circle: a.round, a.trip and then a.round"));
	CHECK(Contains(FailureOf("Plugin.Use", R"({"Plugin": "a.lonely"})"), "a.lonely needs a.missing"));
	CHECK(IsActive(s_Buoys));

	// The project knows a newer one than there is. Data of it might not be understood.
	Run("Project.Set", R"({"Values": {"Plugins": [{"Id": "example.buoys", "Version": "1.3"}]}})");
	CHECK(IsActive(s_Buoys)); // It was loaded before, and that is fine for as long as it runs.
	CHECK(Contains(WriteJson(Reload(s_Buoys)), "this is the older 1.2.0"));
	CHECK_FALSE(IsActive(s_Buoys));

	// One that is newer than the project knew is what the project was used with once it is saved.
	Run("Project.Set", R"({"Values": {"Plugins": [{"Id": "example.buoys", "Version": "1.1"}]}})");
	CHECK(IsActive(s_Buoys));
	Run("Project.Save");
	CHECK_EQ(LoadProjectFile(Project / s_ProjectFileName)->Plugins[0].Version, "1.2.0");
	CHECK_FALSE(Editor->IsProjectModified());
}

TEST_CASE_FIXTURE(PluginFixture, "Whatever throws in a plugin, the editor goes on")
{
	Use(s_Buoys);
	Run("example.buoys/PlaceRow", R"({"Count": 1})");
	const std::string text = Text();
	const auto sizeOf = [&] { return Editor->Commands().All().size() + 1000 * Components.All().size(); };
	const size_t before = sizeOf();

	SUBCASE("while it is loaded")
	{
		for (const char* place :
			{"Constructor", "ProviderName", "Register", "Start", "EditorConstructor", "EditorRegister", "EditorStart"})
		{
			INFO(place);
			SetFault(place);
			const std::string answer = WriteJson(Use(s_Faulty));
			CHECK_MESSAGE(Contains(answer, "thrown in " + std::string(place)), answer);
			CHECK_FALSE(IsActive(s_Faulty));
			CHECK_EQ(sizeOf(), before); // It is there whole or not at all.
			CHECK_EQ(Text(), text);
			CHECK_EQ(CountCopies(), 2);
			SetFault("");
			CHECK(Reload(s_Faulty).Find("Problems")->AsArray().empty());
			CHECK(IsActive(s_Faulty));
			Use(s_Faulty, false);
			CHECK_EQ(sizeOf(), before);
		}
	}
	SUBCASE("while it goes")
	{
		for (const char* place : {"Stop", "EditorStop"})
		{
			INFO(place);
			Use(s_Faulty);
			SetFault(place);
			Use(s_Faulty, false);
			CHECK_EQ(sizeOf(), before);
			CHECK_EQ(CountCopies(), 2);
		}
	}
	SUBCASE("in its commands and tasks")
	{
		Use(s_Faulty);
		SetFault("Edit");
		for (int i = 0; i < 2; i++)
			CHECK(Contains(FailureOf("example.faulty/Edit"), "thrown in Edit"));
		CHECK_EQ(StatusOf(s_Faulty).Failures.size(), 1);
		SetFault("DeadEntity");
		Reload(s_Faulty);
		CHECK(Contains(FailureOf("example.faulty/Edit"), "an entity that does not exist"));
		for (const char* place : {"Task", "Done"})
		{
			SetFault(place);
			const uint64_t log = Log::LastNumber();
			Run("example.faulty/Task");
			CHECK(WaitForLog(log, "thrown in " + std::string(place)));
		}
		for (const char* place : {"SettingsChanged", "EditorSettingsChanged"})
		{
			SetFault(place);
			const uint64_t log = Log::LastNumber();
			Run("Plugin.SetForUser", R"({"Plugin": "example.faulty", "Values": {"Number": 1}})");
			CHECK(WaitForLog(log, "thrown in " + std::string(place)));
		}
	}
	SUBCASE("in its assets")
	{
		Use(s_Faulty);
		REQUIRE(WriteTextFile(Project / "A.thing", "x"));
		for (const char* place : {"ListCompanions", "Open", "Parts", "List"})
		{
			INFO(place);
			SetFault(place);
			const uint64_t log = Log::LastNumber();
			REQUIRE(WriteTextFile(Project / "A.thing", place));
			Run("Asset.Refresh");
			CHECK(WaitForLog(log, "thrown in " + std::string(place)));
			CHECK(FindAsset("example.faulty/Thing", "A"));
			SetFault("");
			REQUIRE(WriteTextFile(Project / "A.thing", "again"));
			Run("Asset.Refresh");
			CHECK(FindAsset("example.faulty/Thing", "One"));
		}
		for (const auto& [place, name] : {std::pair("ReadFile", "A"), std::pair("ReadProvided", "One")})
		{
			SetFault(place);
			const AssetId id = FindAsset("example.faulty/Thing", name);
			REQUIRE(id);
			const Result<std::shared_ptr<const void>> data = Editor->Assets().Load(id, "example.faulty/Thing");
			REQUIRE_FALSE(data);
			CHECK(Contains(data.GetError().Describe(), "thrown in " + std::string(place)));
			SetFault("");
			CHECK(Editor->Assets().Load(id, "example.faulty/Thing"));
		}
	}
	SUBCASE("in its data")
	{
		Use(s_Faulty);
		const std::string id = Create("a");
		SetFault("Check");
		CHECK(Contains(
			FailureOf("Component.Add", With(R"({"Entities": [$1], "Component": "example.faulty/Part"})", {id})),
			"thrown in Check"));
		SetFault("");
		Run("Component.Add", With(R"({"Entities": [$1], "Component": "example.faulty/Part"})", {id}));
		Run("Scene.Save", R"({"Path": "Main.scene"})");
		std::string saved = *ReadTextFile(Project / "Main.scene");
		SetVersion(saved, "example.faulty/Part", "2", "1");
		REQUIRE(WriteTextFile(Project / "Main.scene", saved));
		SetFault("Upgrade");
		CHECK(Contains(WriteJson(Run("Scene.Open", R"({"Path": "Main.scene"})")), "thrown in Upgrade"));
		Run("Scene.Save");
		CHECK_EQ(*ReadTextFile(Project / "Main.scene"), saved);
	}
	SUBCASE("in a game")
	{
		Use(s_Faulty);
		SetFault("System");
		for (int game = 0; game < 2; game++)
		{
			const uint64_t log = Log::LastNumber();
			Run("Play.Start", R"({"Paused": true})");
			Run("Play.Step", R"({"Frames": 10})");
			CHECK_EQ(std::ranges::count_if(Log::ReadAfter(log),
						 [](const LogEntry& entry) { return Contains(entry.Message, "thrown in System"); }),
				1); // Not in each step.
			CHECK_EQ(StatusOf(s_Faulty).Failures.size(), 1);
			// The others go on.
			const Json buoy = Run("Entity.Find", R"({"Components": ["example.buoys/Buoy"]})");
			CHECK_EQ(buoy.Find("Entities")->AsArray().size(), 1);
			CHECK(Contains(FailureOf("Plugin.Reload", R"({"Plugin": "example.faulty"})"), "Play.Stop"));
			Run("Play.Stop");
		}
	}
	SUBCASE("in what scripts call")
	{
		Use(s_Faulty);
		Run("Play.Start", R"({"Paused": true})");
		Run("Play.Step", R"({"Frames": 1})");
		const char* call = R"json({"Text": "Plugins['example.faulty'].Fail()"})json";
		Run("Script.Run", call);
		SetFault("Function");
		for (int i = 0; i < 2; i++)
			CHECK(Contains(FailureOf("Script.Run", call), "thrown in Function"));
		CHECK_EQ(StatusOf(s_Faulty).Failures.size(), 1);
		SetFault("");
		Run("Script.Run", call);
		Run("Play.Stop");
	}
	SetFault("");
	CHECK(IsActive(s_Buoys));
}

TEST_CASE_FIXTURE(PluginFixture, "Plugins are loaded and taken out again and again")
{
	std::shared_ptr<const void> held;
	for (int i = 0; i < 12; i++)
	{
		Use(s_Buoys);
		Use(s_Faulty);
		Run("example.buoys/PlaceRow");
		REQUIRE_EQ(CountCopies(), held ? 5 : 4);
		// An asset that somebody goes on using keeps the code it needs, and that alone.
		if (i % 3 == 0)
			held = *Editor->Assets().Load(FindAsset("example.faulty/Thing", "One"), "example.faulty/Thing");
		if (i % 4 == 1)
			Run("Play.Start", "{}"); // Its world has components of the plugin, and a system.
		if (i % 4 == 1)
			Run("Play.Stop");
		Use(s_Faulty, false);
		Use(s_Buoys, false);
		REQUIRE_EQ(CountCopies(), held ? 1 : 0);
		if (i % 3 == 1)
			held.reset();
		REQUIRE_EQ(CountCopies(), held ? 1 : 0);
	}
	Use(s_Buoys);
	Run("Play.Start");
	Editor.reset(); // In the middle of a game.
	CHECK_EQ(CountCopies(), 0);
}

TEST_CASE_FIXTURE(PluginFixture, "A plugin that ended the program is left out until somebody wants it again")
{
	// What is there when the program ended while it loaded the plugin. No program has this number.
	const std::filesystem::path marker = User / "PluginsBeingLoaded" / s_Buoys;
	REQUIRE(WriteTextFile(marker, "2147483644"));
	CHECK(Contains(WriteJson(Use(s_Buoys)), "the program ended last time"));
	CHECK_FALSE(IsActive(s_Buoys));
	CHECK(Reload(s_Buoys).Find("Problems")->AsArray().empty());
	CHECK(IsActive(s_Buoys));
	CHECK_FALSE(std::filesystem::exists(marker));
}

TEST_CASE_FIXTURE(PluginFixture, "An agent has the tools of a plugin and is told when they come and go")
{
	McpServer mcp([this](std::string_view command, const Json& arguments) { return Editor->Run(command, arguments); });
	const auto call = [&](const std::string& name, const std::string& arguments = "{}")
	{
		return mcp.Answer(R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":")" + name +
						  R"(","arguments":)" + arguments + "}}");
	};
	const auto list = [&] { return mcp.Answer(R"({"jsonrpc":"2.0","id":1,"method":"tools/list"})"); };
	mcp.Answer(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25"}})");
	CHECK_FALSE(Contains(list(), "example_buoys_PlaceRow"));
	CHECK_EQ(mcp.TakeNotice(), "");
	call("Plugin_Use", R"({"Plugin": "example.buoys"})");
	CHECK(Contains(mcp.TakeNotice(), "notifications/tools/list_changed"));
	CHECK_EQ(mcp.TakeNotice(), ""); // Once is enough.
	CHECK(Contains(call("example_buoys_PlaceRow"), "Entities"));
	CHECK(Contains(list(), "example_buoys_PlaceRow"));
	CHECK_EQ(mcp.TakeNotice(), "");
	call("Edit_Undo");
	call("Edit_Undo");
	CHECK(Contains(mcp.TakeNotice(), "list_changed"));
}

TEST_CASE_FIXTURE(PluginFixture, "Saved settings that cannot be read are not lost")
{
	const std::filesystem::path file = User / "PluginSettings" / (s_Buoys + ".json");
	const std::string wrong = R"({"format": 1, "kind": "PluginSettings", "version": 1, "settings": {"Greeting": 7}})";
	REQUIRE(WriteTextFile(file, wrong));
	Run("Project.Set",
		R"({"Values": {"Plugins": [{"Id": "example.buoys", "Version": "1.0", "Settings": {"MostSides": "many"}}]}})");
	REQUIRE(IsActive(s_Buoys));
	const Json about = Run("Plugin.Read", R"({"Plugin": "example.buoys"})");
	CHECK_FALSE(about.Find("ForUser")->Find("Problem")->IsNull());
	CHECK_FALSE(about.Find("ForProject")->Find("Problem")->IsNull());
	CHECK(Contains(FailureOf("Plugin.SetForUser", R"({"Plugin": "example.buoys", "Values": {"Greeting": "a"}})"),
		"cannot be read and would be lost"));
	CHECK(Contains(FailureOf("Plugin.SetForProject", R"({"Plugin": "example.buoys", "Values": {"MostSides": 5}})"),
		"cannot be read and would be lost"));
	CHECK_EQ(*ReadTextFile(file), wrong);
}

TEST_SUITE_END();
