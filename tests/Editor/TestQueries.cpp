#include "Editor/SessionFixture.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/File.h"

#include <map>
#include <set>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct QueryFixture : SessionFixture
{
	// "Crate Barrel (3)": the names of what is found, and how many there are.
	std::string Find(std::string_view arguments)
	{
		const Json found = Run("Entity.Find", arguments);
		std::string out;
		for (const Json& entity : found.Find("Entities")->AsArray())
			out += entity.Find("Name")->AsString() + " ";
		return out + "(" + std::to_string(found.Find("Count")->AsInteger()) + ")";
	}
};

} // namespace

TEST_SUITE_BEGIN("Queries");

TEST_CASE_FIXTURE(QueryFixture, "Entities are found by name, component and place")
{
	const std::string house = Create("House");
	const std::string room = Create("Room", house);
	Create("Lamp 1", room);
	Create("Lamp 2");
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "Health"})", {room}));
	CHECK_EQ(Find("{}"), "House Room Lamp 1 Lamp 2 (4)");
	CHECK_EQ(Find(R"({"Name": "Lamp*"})"), "Lamp 1 Lamp 2 (2)");
	CHECK_EQ(Find(R"({"Name": "Lamp*", "Most": 1})"), "Lamp 1 (2)");
	CHECK_EQ(Find(With(R"({"Below": $1})", {house})), "Room Lamp 1 (2)");
	CHECK_EQ(Find(R"({"Components": ["Health", "Transform"]})"), "Room (1)");
	CHECK_EQ(Find(R"({"Components": ["Marker"]})"), "(0)");
	CHECK_EQ(WriteJson(Run("Entity.Find", R"({"Name": "Room"})").Find("Entities")->AsArray()[0], JsonStyle::Compact),
		With(R"({"Entity":$2,"Name":"Room","Parent":$1,"Components":["Health","Transform"]})", {house, room}));
	CHECK(FailureOf("Entity.Find", R"({"Components": ["Heath"]})").find("Did you mean 'Health'?") != std::string::npos);
	CHECK_EQ(FailureOf("Entity.Find", R"({"Below": "00000000000000ff"})"),
		"there is no entity with the id 00000000000000ff");
}

TEST_CASE_FIXTURE(QueryFixture, "An entity is read with all that is on it, and where it is in the world")
{
	const std::string parent = Create("Parent");
	const std::string child = Create("Child", parent);
	Run("Component.Set", With(R"({"Entities": [$1], "Component": "Transform",
		"Values": {"Position": [10, 0, 0], "Rotation": [0, 90, 0], "Scale": [2, 2, 2]}})",
							 {parent}));
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "Transform", "Values": {"Position.z": -1}})", {child}));
	const Json read = Run("Entity.Read", With(R"({"Entities": [$1, $2]})", {parent, child}));
	const Json& first = read.Find("Entities")->AsArray()[0];
	const Json& second = read.Find("Entities")->AsArray()[1];
	CHECK_EQ(WriteJson(*first.Find("Children"), JsonStyle::Compact), With("[$1]", {child}));
	CHECK_EQ(second.Find("Parent")->AsString(), parent);
	CHECK_EQ(second.Find("Components")->Find("Transform")->Find("Position")->AsArray()[2].AsReal(), -1);
	const Json& place = *second.Find("InWorld");
	CHECK_EQ(place.Find("Position")->AsArray()[0].AsReal(), doctest::Approx(8));
	CHECK_EQ(place.Find("Degrees")->AsArray()[1].AsReal(), doctest::Approx(90));
	CHECK_EQ(place.Find("Scale")->AsArray()[1].AsReal(), doctest::Approx(2));
	CHECK_EQ(second.Find("Unreadable"), nullptr);
}

TEST_CASE_FIXTURE(QueryFixture, "The types of components are listed with what is valid")
{
	const Json all = Run("Component.Types", R"({"Schemas": false})");
	CHECK_EQ(all.Find("Types")->AsArray().size(), Components.All().size());
	CHECK_EQ(all.Find("Types")->AsArray()[0].Find("Schema"), nullptr);
	const Json one = Run("Component.Types", R"({"Names": ["Health"]})");
	REQUIRE_EQ(one.Find("Types")->AsArray().size(), 1);
	const Json& points = *one.Find("Types")->AsArray()[0].Find("Schema")->Find("properties")->Find("Points");
	CHECK_EQ(
		WriteJson(points, JsonStyle::Compact), R"({"type":"integer","minimum":0,"maximum":2147483647,"default":100})");
	CHECK(FailureOf("Component.Types", R"({"Names": ["Heath"]})").find("Did you mean 'Health'?") != std::string::npos);
}

TEST_CASE_FIXTURE(QueryFixture, "The log is read on from where the last answer ended")
{
	const int64_t start = Run("Editor.State").Find("LastLogLine")->AsInteger();
	const auto read = [&](int64_t after, std::string_view more = "")
	{ return Run("Log.Read", "{\"After\": " + std::to_string(after) + std::string(more) + "}"); };
	Log::Info("Test", "one");
	Log::Debug("Test", "two");
	Log::Error("Test", "three");
	const Json first = read(start, ", \"Most\": 1");
	REQUIRE_EQ(first.Find("Lines")->AsArray().size(), 1);
	CHECK_EQ(first.Find("Lines")->AsArray()[0].Find("Message")->AsString(), "one");
	CHECK(first.Find("HasMore")->AsBool());
	const Json second = read(first.Find("Last")->AsInteger());
	REQUIRE_EQ(second.Find("Lines")->AsArray().size(), 1);
	CHECK_EQ(second.Find("Lines")->AsArray()[0].Find("Level")->AsString(), "Error");
	CHECK_FALSE(second.Find("HasMore")->AsBool());
	const Json third = read(second.Find("Last")->AsInteger());
	CHECK(third.Find("Lines")->AsArray().empty());
	CHECK_EQ(*third.Find("Last"), *second.Find("Last"));
}

TEST_CASE_FIXTURE(QueryFixture, "The state says what is open and what can be undone")
{
	Json state = Run("Editor.State");
	CHECK(state.Find("Project")->IsNull());
	CHECK(state.Find("Undo")->IsNull());
	Create("Tree");
	Create("Bush");
	Run("Edit.Undo");
	state = Run("Editor.State");
	CHECK_EQ(WriteJson(*state.Find("Scene"), JsonStyle::Compact), R"({"Path":null,"IsModified":true,"Entities":1})");
	CHECK_EQ(state.Find("Undo")->AsString(), "Create entity");
	CHECK_EQ(state.Find("Redo")->AsString(), "Create entity");
	CHECK_EQ(
		WriteJson(Run("Edit.History"), JsonStyle::Compact), R"({"Done":["Create entity"],"Undone":["Create entity"]})");
}

TEST_CASE_FIXTURE(QueryFixture, "A query changes nothing")
{
	const std::string entity =
		Run("Entity.Create", R"({"Name": "Tree", "Components": {"Animator": {}, "Atmosphere": {}, "TileMap": {},
			"EditableMesh": {}}})")
			.Find("Entity")
			->AsString();
	const std::map<std::string, std::string> arguments{
		{"Entity.Read", With(R"({"Entities": [$1]})", {entity})},
		{"Animator.Read", With(R"({"Entity": $1})", {entity})},
		{"Atmosphere.Read", With(R"({"Entity": $1})", {entity})},
		{"Asset.Read", With(R"({"Assets": [$1]})", {BuiltInMesh("Cube").ToText()})},
		{"Animation.Read", With(R"({"Animation": $1})", {BuiltInMesh("Cube").ToText()})},
		{"AnimationGraph.Read", With(R"({"Graph": $1})", {BuiltInMesh("Cube").ToText()})},
		{"Sheet.Read", With(R"({"Texture": $1})", {BuiltInMesh("Cube").ToText()})},
		{"Shader.Read", With(R"({"Shader": $1})", {BuiltInMesh("Cube").ToText()})},
		{"TileMap.Read", With(R"({"Entity": $1})", {entity})},
		{"Mesh.Read", With(R"({"Entity": $1})", {entity})},
		{"View.Pick", R"({"At": [640, 360]})"},
		{"Prefab.Changes", With(R"({"Entity": $1})", {entity})},
		{"Physics.CastRay", R"({"From": [0, 9, 0], "To": [0, 0, 0]})"},
		{"Physics.Overlap", R"({"At": [0, 0, 0]})"},
		{"Script.Read", R"({"Script": "Scripts/Player.lua"})"},
	};
	const std::string before = Text();
	const uint64_t state = Editor->GetHistory().State();
	int count = 0;
	for (const auto& command : Editor->Commands().All())
		if (command->Kind == CommandKind::Query)
		{
			INFO(command->Id);
			const auto given = arguments.find(command->Id);
			const Result<Json> result =
				Editor->Run(command->Id, *ReadJson(given == arguments.end() ? "{}" : given->second));
			// There is neither a project here nor an animation, a graph, a texture, a shader, a prefab, a plugin or a
			// game that runs.
			const std::set<std::string> failing{"Project.Read", "Animation.Read", "AnimationGraph.Read", "Sheet.Read",
				"Shader.Read", "Prefab.Changes", "Plugin.Read", "Sound.Levels", "Script.Read", "Script.Problems"};
			CHECK_EQ(result.IsOk(), !failing.contains(command->Id));
			count++;
		}
	CHECK_GE(count, 10);
	CHECK_EQ(Text(), before);
	CHECK_EQ(Editor->GetHistory().State(), state);
}

TEST_SUITE_END();
