// What is done with prefabs in the editor, and that all of it can be taken back.
#include "Editor/SessionFixture.h"
#include "Engine/Core/File.h"
#include "Engine/Reflect/Value.h"
#include "Engine/Script/Script.h"
#include "Engine/World/Prefab.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

#include <array>
#include <chrono>
#include <format>
#include <map>
#include <random>
#include <thread>

using namespace Engine;
using namespace Engine::Editor;
using Samples::Everything;
using Samples::Health;

namespace
{

struct PrefabFixture : SessionFixture
{
	PrefabFixture()
		: Game(std::filesystem::weakly_canonical(Temporary / "Game"))
	{
		Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Game)}})));
	}
	std::string Do(std::string_view command, const std::string& arguments, const std::vector<std::string>& ids,
		const char* answer = nullptr)
	{
		const Json result = Run(command, With(arguments, ids));
		return answer ? result.Find(answer)->AsString() : "";
	}
	// A lamp with a bulb and a shade, which has a screw; the bulb names the shade.
	std::string MakeLamp()
	{
		const std::string lamp = Create("Lamp"), bulb = Create("Bulb", lamp), shade = Create("Shade", lamp);
		Create("Screw", shade);
		Do("Component.Add",
			R"({"Entities": [$1], "Component": "Everything", "Fields": {"Text": "warm", "Target": $2}})",
			{bulb, shade});
		Do("Component.Add", R"({"Entities": [$1], "Component": "Health"})", {shade});
		return lamp;
	}
	std::string MakePrefab(const std::string& entity, const std::string& name)
	{
		return Do(
			"Prefab.Create", std::format(R"({{"Entity": $1, "Path": "Prefabs/{}.prefab"}})", name), {entity}, "Prefab");
	}
	std::string Place(const std::string& prefab, const std::string& name, const std::string& parent = {})
	{
		return Do("Prefab.Place",
			std::format(R"({{"Prefab": $1, "Name": "{}", "Parent": {}, "Position": [1, 2, 3]}})", name,
				parent.empty() ? "null" : "\"" + parent + "\""),
			{prefab}, "Entity");
	}
	std::string Part(const std::string& copy, std::string_view name) const
	{
		const World& world = Editor->Scene();
		for (const Entity entity : world.InOrder(Find(copy)))
			if (world.NameOf(entity) == name)
				return world.IdOf(entity).ToText();
		FAIL("there is no " << name);
		return {};
	}
	void SetText(const std::string& entity, const std::string& text)
	{
		Do("Component.Set", R"({"Entities": [$1], "Component": "Everything", "Values": {"Text": ")" + text + "\"}}",
			{entity});
	}
	const std::string& TextOf(const std::string& entity) const { return Get<Everything>(entity).Text; }
	std::string Changes(const std::string& entity)
	{
		std::string out;
		const Json changes = Run("Prefab.Changes", With(R"({"Entity": $1})", {entity}));
		for (const Json& change : changes.Find("Changes")->AsArray())
		{
			out += (out.empty() ? "" : ", ") + change.Find("Kind")->AsString();
			for (const char* const name : {"Name", "Component", "Field"})
				if (const Json* value = change.Find(name); value && value->IsString())
					out += " " + value->AsString();
		}
		return out;
	}
	std::string FileOf(const std::string& name) const
	{
		return *ReadTextFile(Game / "Prefabs" / PathFromUtf8(name + ".prefab"));
	}
	// All there is, also what does not stand in the scene's file.
	std::string All() const
	{
		std::string out = Text();
		const World& world = Editor->Scene();
		for (const Entity entity : world.InOrder())
		{
			out += world.IdOf(entity).ToText() + " " + world.NameOf(entity);
			for (const std::string& name : world.ComponentsOf(entity))
				out += " " + name + WriteJson(world.Read(entity, name)->Fields, JsonStyle::Compact);
			out += "\n";
		}
		return out;
	}
	// The scene as it comes back from its file.
	std::string Reloaded()
	{
		PrefabBook prefabs(Components, Editor->Assets());
		const Result<LoadedScene> scene = LoadScene(Components, *ReadJson(Text()), {}, &prefabs);
		REQUIRE_MESSAGE(scene.IsOk(), scene.GetError().Describe());
		return WriteJson(Engine::SaveScene(*scene->Content));
	}

	Tests::TemporaryFolder Temporary;
	std::filesystem::path Game;
};

} // namespace

TEST_SUITE_BEGIN("PrefabCommands");

TEST_CASE_FIXTURE(PrefabFixture, "An entity becomes a prefab, and the first copy of it")
{
	const std::string lamp = MakeLamp(), table = Create("Table");
	Do("Entity.Place", R"({"Entities": [{"Entity": $1, "Position": [1, 2, 3], "Scale": [2, 2, 2]}]})", {lamp});
	Do("Component.Set", R"({"Entities": [$1], "Component": "Everything", "Values": {"Target": $2}})",
		{Part(lamp, "Bulb"), table});
	const std::string before = All();
	const Json made = Run("Prefab.Create", With(R"({"Entity": $1, "Path": "Prefabs/Lamp.prefab"})", {lamp}));
	CHECK_EQ(WriteJson(*made.Find("OnlyInScene"), JsonStyle::Compact), R"(["Everything of \"Bulb\""])");
	CHECK_EQ(Tree(), "Lamp(Bulb Shade(Screw)) Table");
	CHECK_EQ(Get<Transform>(lamp).Position, vec3(1, 2, 3));
	CHECK_EQ(Changes(lamp), "Value Bulb Everything Target");
	const std::string all = All();
	CHECK_EQ(all.substr(all.find("\n}\n")), before.substr(before.find("\n}\n"))); // Nothing about the entities is new.
	CHECK_EQ(Text().find("\"Screw\""), std::string::npos);

	const std::string second = Place(made.Find("Prefab")->AsString(), "Lamp 2");
	CHECK_EQ(Tree(), "Lamp(Bulb Shade(Screw)) Table Lamp 2(Bulb Shade(Screw))");
	CHECK_EQ(Get<Transform>(second).Position, vec3(1, 2, 3));
	CHECK_EQ(Get<Transform>(second).Scale, vec3(2));
	CHECK_FALSE(Get<Everything>(Part(second, "Bulb")).Target);
	CHECK_EQ(Reloaded(), Text());

	Run("Edit.Undo");
	CHECK_EQ(All(), all);
	Run("Edit.Undo");
	CHECK_EQ(All(), before);
	Run("Edit.Redo");
	Run("Edit.Redo");
	CHECK_EQ(Tree(), "Lamp(Bulb Shade(Screw)) Table Lamp 2(Bulb Shade(Screw))");

	CHECK_EQ(FailureOf("Prefab.Create", With(R"({"Entity": $1, "Path": "A.scene"})", {table})),
		"A.scene: the name of a prefab's file has to end in .prefab");
	CHECK_EQ(FailureOf("Prefab.Create", With(R"({"Entity": $1, "Path": "A.prefab"})", {Part(lamp, "Bulb")})),
		"\"Bulb\" is only a part of \"Lamp\", which is the copy of a prefab");
	CHECK_NE(FailureOf("Prefab.Create", With(R"({"Entity": $1, "Path": "Prefabs/Lamp.prefab"})", {table})), "no error");
	CHECK_NE(
		FailureOf("Asset.Set", With(R"({"Asset": $1, "Values": {"Versions": {}}})", {made.Find("Prefab")->AsString()}))
			.find("is changed by opening it"),
		std::string::npos);
}

TEST_CASE_FIXTURE(PrefabFixture, "What is different about a copy goes into its prefab or away")
{
	const std::string first = MakeLamp(), prefab = MakePrefab(first, "Lamp");
	const std::string second = Place(prefab, "Lamp 2"), third = Place(prefab, "Lamp 3");
	const std::string bulb = Part(second, "Bulb"), otherBulb = Part(third, "Bulb"), firstBulb = Part(first, "Bulb");
	SetText(bulb, "red");
	SetText(otherBulb, "blue");
	Do("Component.Set", R"({"Entities": [$1], "Component": "Everything", "Values": {"Number": 3}})", {bulb});
	CHECK_EQ(Changes(bulb), "Value Bulb Everything Number, Value Bulb Everything Text");
	const std::string before = All(), file = FileOf("Lamp");

	Do("Prefab.Apply", R"({"Entity": $1, "Component": "Everything", "Field": "Text"})", {bulb});
	CHECK_EQ(TextOf(firstBulb), "red");
	CHECK_EQ(TextOf(bulb), "red");
	CHECK_EQ(TextOf(otherBulb), "blue");
	CHECK_EQ(Changes(second), "Value Bulb Everything Number");
	CHECK_NE(FileOf("Lamp").find("\"red\""), std::string::npos);
	CHECK_EQ(Reloaded(), Text());
	const std::string after = All(), newFile = FileOf("Lamp");
	Run("Edit.Undo");
	CHECK_EQ(All(), before);
	CHECK_EQ(FileOf("Lamp"), file);
	Run("Edit.Redo");
	CHECK_EQ(All(), after);
	CHECK_EQ(FileOf("Lamp"), newFile);

	Do("Prefab.Revert", R"({"Entity": $1, "Component": "Everything"})", {bulb});
	CHECK_EQ(Get<Everything>(bulb).Number, 7);
	CHECK_EQ(Changes(second), "");
	Do("Prefab.Revert", R"({"Entity": $1})", {third});
	CHECK_EQ(TextOf(otherBulb), "red");
	Run("Edit.Undo");
	Run("Edit.Undo");
	CHECK_EQ(All(), after);

	CHECK_EQ(FailureOf("Prefab.Apply", With(R"({"Entity": $1, "Component": "Everything", "Field": "Real"})", {bulb})),
		"Everything.Real of \"Bulb\" is as in the prefab. Prefab.Changes lists what is not");
	CHECK_EQ(FailureOf("Prefab.Revert", With(R"({"Entity": $1, "Field": "Real"})", {bulb})),
		"with a Field its Component has to be named");
	Do("Component.Add", R"({"Entities": [$1], "Component": "Health"})", {bulb});
	CHECK_EQ(FailureOf("Prefab.Revert", With(R"({"Entity": $1, "Component": "Health", "Field": "Points"})", {bulb})),
		"the Health of \"Bulb\" is all its own, so no field of it can be chosen. Leave out Field");
	Do("Prefab.Apply", R"({"Entity": $1, "Component": "Health"})", {bulb});
	CHECK(Editor->Scene().Has<Health>(Find(firstBulb)));
	CHECK_EQ(FailureOf("Prefab.Revert", With(R"({"Entity": $1})", {Create("Alone")})),
		"\"Alone\" belongs to no copy of a prefab");
}

TEST_CASE_FIXTURE(PrefabFixture, "A whole copy goes into its prefab, with what is below it")
{
	const std::string first = MakeLamp(), prefab = MakePrefab(first, "Lamp");
	const std::string second = Place(prefab, "Lamp 2");
	const std::string bulb = Part(second, "Bulb"), shade = Part(second, "Shade");
	const std::string moth = Create("Moth", bulb), wing = Create("Wing", moth), table = Create("Table");
	Do("Component.Add", R"({"Entities": [$1], "Component": "Everything", "Fields": {"Target": $2}})", {moth, shade});
	Do("Component.Add", R"({"Entities": [$1], "Component": "Everything", "Fields": {"Target": $2}})", {wing, table});
	Do("Component.Set", R"({"Entities": [$1], "Component": "Everything", "Values": {"Target": $2}})", {bulb, moth});
	Do("Entity.Delete", R"({"Entities": [$1]})", {Part(second, "Screw")});
	Do("Entity.Rename", R"({"Entity": $1, "Name": "Hat"})", {shade});
	CHECK_EQ(Changes(second), "Value Bulb Everything Target, Name Hat, Deleted Screw, New Moth");
	const std::string before = All(), file = FileOf("Lamp");

	const Json answer = Run("Prefab.Apply", With(R"({"Entity": $1})", {second}));
	CHECK_EQ(WriteJson(*answer.Find("OnlyInScene"), JsonStyle::Compact), R"(["Everything of \"Wing\""])");
	CHECK_EQ(Tree(), "Lamp(Bulb(Moth(Wing)) Hat) Lamp 2(Bulb(Moth(Wing)) Hat) Table");
	CHECK_EQ(Changes(second), "Value Wing Everything Target");
	CHECK_EQ(Changes(first), "");
	CHECK_EQ(Get<Everything>(wing).Target.ToText(), table); // It is the same entity.
	CHECK_EQ(Get<Everything>(moth).Target.ToText(), shade);
	CHECK_EQ(Get<Everything>(Part(first, "Moth")).Target.ToText(), Part(first, "Hat"));
	CHECK_EQ(Get<Everything>(Part(first, "Bulb")).Target.ToText(), Part(first, "Moth"));
	CHECK_FALSE(Get<Everything>(Part(first, "Wing")).Target);
	CHECK_EQ(Reloaded(), Text());
	const std::string after = All(), newFile = FileOf("Lamp");
	for (int i = 0; i < 2; i++)
	{
		Run("Edit.Undo");
		CHECK_EQ(All(), before);
		CHECK_EQ(FileOf("Lamp"), file);
		Run("Edit.Redo");
		CHECK_EQ(All(), after);
		CHECK_EQ(FileOf("Lamp"), newFile);
	}
	Run("Edit.Undo");

	// One of them alone, and a part that comes back alone.
	Do("Prefab.Apply", R"({"Entity": $1})", {moth});
	CHECK_EQ(Tree(), "Lamp(Bulb(Moth(Wing)) Shade(Screw)) Lamp 2(Bulb(Moth(Wing)) Hat) Table");
	CHECK_EQ(FailureOf("Prefab.Apply", With(R"({"Entity": $1, "Field": "Name"})", {second})),
		"the name of a copy's first entity is always its own");
	Do("Prefab.Apply", R"({"Entity": $1, "Field": "Name"})", {shade});
	CHECK_EQ(Changes(second), "Value Bulb Everything Target, Value Wing Everything Target, Deleted Screw");
	Run("Edit.Undo");
	const Json changes = Run("Prefab.Changes", With(R"({"Entity": $1})", {second}));
	std::string screw;
	for (const Json& change : changes.Find("Changes")->AsArray())
		if (*change.Find("Kind") == Json("Deleted"))
			screw = change.Find("Part")->AsString();
	Do("Prefab.Revert", R"({"Entity": $1, "Part": $2})", {second, screw});
	CHECK_EQ(Tree(), "Lamp(Bulb(Moth(Wing)) Shade(Screw)) Lamp 2(Bulb(Moth(Wing)) Hat(Screw)) Table");
	const std::string leaf = Create("Leaf", shade);
	CHECK_EQ(FailureOf("Prefab.Revert", With(R"({"Entity": $1})", {leaf})),
		"\"Leaf\" was put there by the scene, so the prefab has nothing in its place. Entity.Delete removes it");
}

TEST_CASE_FIXTURE(
	PrefabFixture, "Copies are deleted, duplicated and moved as a whole, and their parts stay where they are")
{
	const std::string first = MakeLamp(), prefab = MakePrefab(first, "Lamp"), table = Create("Table");
	const std::string bulb = Part(first, "Bulb"), shade = Part(first, "Shade");
	SetText(bulb, "red");
	const std::string moth = Create("Moth", bulb);
	Do("Component.Add", R"({"Entities": [$1], "Component": "Everything", "Fields": {"Target": $2}})", {moth, shade});
	Do("Component.Set", R"({"Entities": [$1], "Component": "Everything", "Values": {"Target": $2}})", {bulb, moth});
	const std::string before = All();

	Do("Entity.Delete", R"({"Entities": [$1]})", {first});
	CHECK_EQ(Tree(), "Table");
	Run("Edit.Undo");
	CHECK_EQ(All(), before);

	const Json copies = Run("Entity.Duplicate", With(R"({"Entities": [$1]})", {first}));
	const std::string second = copies.Find("Entities")->AsArray()[0].AsString();
	CHECK_EQ(Tree(), "Lamp(Bulb(Moth) Shade(Screw)) Lamp 2(Bulb(Moth) Shade(Screw)) Table");
	CHECK_EQ(Changes(second), Changes(first));
	CHECK_EQ(TextOf(Part(second, "Bulb")), "red");
	CHECK_EQ(Get<Everything>(Part(second, "Bulb")).Target.ToText(), Part(second, "Moth"));
	CHECK_EQ(Get<Everything>(Part(second, "Moth")).Target.ToText(), Part(second, "Shade"));
	CHECK_EQ(Reloaded(), Text());
	const std::string after = All();
	Run("Edit.Undo");
	CHECK_EQ(All(), before);
	Run("Edit.Redo");
	CHECK_EQ(All(), after);

	Do("Entity.Duplicate", R"({"Entities": [$1]})", {bulb}); // A part by itself becomes something of the scene.
	CHECK_EQ(Tree(), "Lamp(Bulb(Moth) Shade(Screw) Bulb 2(Moth)) Lamp 2(Bulb(Moth) Shade(Screw)) Table");
	Do("Entity.Create", R"({"Name": "First", "Parent": $1, "Index": 0})", {first});
	Do("Entity.Reparent", R"({"Entities": [$1], "Parent": $2, "Index": 0})", {table, first});
	CHECK_EQ(Tree(), "Lamp(Bulb(Moth) Shade(Screw) Table First Bulb 2(Moth)) Lamp 2(Bulb(Moth) Shade(Screw))");
	CHECK_EQ(Reloaded(), Text());
	CHECK_EQ(FailureOf("Entity.Reparent", With(R"({"Entities": [$1], "Parent": null})", {bulb})),
		"\"Bulb\" is a part of \"Lamp\", a copy of a prefab, and stays where the prefab has it. Prefab.Unpack makes "
		"ordinary entities of them, and Scene.Open opens the prefab");
	Do("Entity.Reparent", R"({"Entities": [$1], "Parent": $2})", {second, table});
	CHECK_EQ(Tree(), "Lamp(Bulb(Moth) Shade(Screw) Table(Lamp 2(Bulb(Moth) Shade(Screw))) First Bulb 2(Moth))");
	CHECK_EQ(Reloaded(), Text());
	while (Editor->GetHistory().Position() > 0)
		Run("Edit.Undo");
	CHECK_EQ(Tree(), "");
	while (Editor->GetHistory().CanRedo())
		Run("Edit.Redo");
	CHECK_EQ(Tree(), "Lamp(Bulb(Moth) Shade(Screw) Table(Lamp 2(Bulb(Moth) Shade(Screw))) First Bulb 2(Moth))");
}

TEST_CASE_FIXTURE(PrefabFixture, "Unpacked entities stay as they are, and prefabs that were inside go on")
{
	const std::string lamp = MakeLamp(), lampPrefab = MakePrefab(lamp, "Lamp"), room = Create("Room");
	const std::string onTable = Place(lampPrefab, "Table lamp", room);
	SetText(Part(onTable, "Bulb"), "dim");
	const std::string roomPrefab = MakePrefab(room, "Room"), copy = Place(roomPrefab, "Room 2");
	SetText(Part(copy, "Bulb"), "off");
	const World& world = Editor->Scene();
	const std::string inner = Part(copy, "Table lamp");
	CHECK_FALSE(world.LinkOf(Find(inner)));
	const std::string before = All(), entities = before.substr(before.find("\n}\n"));

	const std::string twin =
		Run("Entity.Duplicate", With(R"({"Entities": [$1]})", {inner})).Find("Entities")->AsArray()[0].AsString();
	REQUIRE(world.LinkOf(Find(twin)));
	CHECK_EQ(world.LinkOf(Find(twin))->Prefab.ToText(), lampPrefab);
	CHECK_EQ(TextOf(Part(twin, "Bulb")), "off");
	Run("Edit.Undo");
	CHECK_EQ(All(), before);

	Do("Prefab.Unpack", R"({"Entity": $1})", {copy});
	CHECK_FALSE(world.LinkOf(Find(copy)));
	REQUIRE(world.LinkOf(Find(inner)));
	CHECK_EQ(Changes(inner), "Value Bulb Everything Text");
	const std::string unpacked = All();
	CHECK_EQ(unpacked.substr(unpacked.find("\n}\n")), entities);
	CHECK_EQ(Reloaded(), Text());
	SetText(Part(lamp, "Bulb"), "x");
	Do("Prefab.Apply", R"({"Entity": $1})", {lamp});
	CHECK_EQ(TextOf(Part(inner, "Bulb")), "off");
	Run("Edit.Undo");
	Run("Edit.Undo");
	Run("Edit.Undo");
	CHECK_EQ(All(), before);
	Do("Prefab.Unpack", R"({"Entity": $1, "All": true})", {copy});
	CHECK_FALSE(world.LinkOf(Find(inner)));

	CHECK_EQ(FailureOf("Prefab.Unpack", With(R"({"Entity": $1})", {copy})), "\"Room 2\" is no copy of a prefab");
	// A copy whose first entity becomes a prefab of its own is a copy of that, which is one of the first.
	SetText(Part(lamp, "Bulb"), "red");
	Create("Moth", Part(lamp, "Bulb"));
	Create("Hook", lamp);
	const std::string asCopy = All();
	MakePrefab(lamp, "Lamp with a moth");
	Run("Edit.Undo");
	CHECK_EQ(All(), asCopy);
	Run("Edit.Undo");
	Run("Edit.Undo");
	const std::string red = MakePrefab(lamp, "Red lamp"), redCopy = Place(red, "Red 2");
	CHECK_EQ(TextOf(Part(redCopy, "Bulb")), "red");
	CHECK_NE(FileOf("Red lamp").find(lampPrefab), std::string::npos);
	CHECK_EQ(FileOf("Red lamp").find("Screw"), std::string::npos);
	CHECK_EQ(Reloaded(), Text());
	Do("Prefab.Unpack", R"({"Entity": $1})", {redCopy});
	REQUIRE(world.LinkOf(Find(redCopy)));
	CHECK_EQ(world.LinkOf(Find(redCopy))->Prefab.ToText(), lampPrefab);
	CHECK_EQ(Changes(redCopy), "Value Bulb Everything Text");
}

TEST_CASE_FIXTURE(PrefabFixture, "A prefab is opened, changed and saved like a scene")
{
	const std::string lamp = MakeLamp(), prefab = MakePrefab(lamp, "Lamp");
	Place(prefab, "Lamp 2");
	const std::string room = Create("Room");
	Place(prefab, "In room", room);
	const std::string roomPrefab = MakePrefab(room, "Room");
	Run("Scene.Save", R"({"Path": "Main.scene"})");

	Run("Scene.Open", R"({"Path": "Prefabs/Lamp.prefab"})");
	CHECK_EQ(Editor->OpenPrefab().ToText(), prefab);
	CHECK_EQ(Tree(), "Lamp(Bulb Shade(Screw))");
	const std::string top = Part(Editor->Scene().IdOf(Editor->Scene().InOrder()[0]).ToText(), "Lamp");
	const std::string bulb = Part(top, "Bulb");
	SetText(bulb, "cold");
	Do("Entity.Reparent", R"({"Entities": [$1], "Parent": $2})", {Part(top, "Screw"), top});
	CHECK(Editor->IsModified());
	CHECK_EQ(FailureOf("Prefab.Place", With(R"({"Prefab": $1, "Parent": $2})", {prefab, top})),
		"the prefab Lamp would contain itself");
	CHECK_EQ(FailureOf("Prefab.Place", With(R"({"Prefab": $1, "Parent": $2})", {roomPrefab, top})),
		"the prefab Lamp would contain itself");
	const std::string beside = Create("Beside");
	CHECK_NE(FailureOf("Scene.Save").find("here \"Lamp\" and \"Beside\" stand side by side"), std::string::npos);
	Do("Entity.Reparent", R"({"Entities": [$1], "Parent": $2})", {beside, top});
	Run("Scene.Save");
	CHECK_FALSE(Editor->IsModified());

	Run("Scene.Open", R"({"Path": "Main.scene"})");
	CHECK_FALSE(Editor->OpenPrefab());
	CHECK_EQ(
		Tree(), "Lamp(Bulb Shade Screw Beside) Lamp 2(Bulb Shade Screw Beside) Room(In room(Bulb Shade Screw Beside))");
	CHECK_EQ(TextOf(Part(room, "Bulb")), "cold");

	// Saved under another name it is another one.
	Run("Scene.Open", R"({"Path": "Prefabs/Lamp.prefab"})");
	Run("Scene.Save", R"({"Path": "Prefabs/Torch.prefab"})");
	CHECK_NE(Editor->OpenPrefab().ToText(), prefab);
	CHECK_EQ(FailureOf("Scene.Save", R"({"Path": "Torch.txt"})"),
		"Torch.txt: the name of a scene's file has to end in .scene, that of a prefab's in .prefab");
	CHECK_EQ(FailureOf("Scene.Open", R"({"Path": "Prefabs/None.prefab", "DiscardChanges": true})")
				 .find("there is no such prefab"),
		FailureOf("Scene.Open", R"({"Path": "Prefabs/None.prefab", "DiscardChanges": true})").size() -
			std::string("there is no such prefab in the project").size());
}

TEST_CASE_FIXTURE(
	PrefabFixture, "What another program does to a prefab arrives, and steps from before it can be undone")
{
	const std::string lamp = MakeLamp(), prefab = MakePrefab(lamp, "Lamp"), bulb = Part(lamp, "Bulb");
	const std::string screw = Part(lamp, "Screw");
	SetText(bulb, "red");
	Do("Component.Set", R"({"Entities": [$1], "Component": "Health", "Values": {"Points": 5}})", {Part(lamp, "Shade")});
	Do("Component.Add", R"({"Entities": [$1], "Component": "Health"})", {screw});
	const std::string nail = Create("Nail", screw);
	Run("Scene.Save", R"({"Path": "Main.scene"})");

	// It gets another number, and loses the screw.
	std::string file = FileOf("Lamp");
	const auto replace = [&](std::string_view from, std::string_view to)
	{
		REQUIRE_NE(file.find(from), std::string::npos);
		file.replace(file.find(from), from.size(), to);
	};
	replace("\"Number\": 7", "\"Number\": 9");
	const size_t at = file.rfind(",\n\t\t{");
	file = file.substr(0, at) + "\n\t]\n}\n";
	REQUIRE(WriteTextFile(Game / "Prefabs/Lamp.prefab", file).IsOk());
	Run("Asset.Refresh");
	CHECK_EQ(Get<Everything>(bulb).Number, 9);
	CHECK_EQ(TextOf(bulb), "red");
	CHECK_EQ(Tree(), "Lamp(Bulb Shade Nail)");
	CHECK_FALSE(Editor->IsModified()); // The prefab has changed, not the scene.
	CHECK_EQ(Reloaded(), Text());

	Run("Edit.Undo"); // The nail.
	CHECK_EQ(Tree(), "Lamp(Bulb Shade)");
	Run("Edit.Undo"); // The health of a screw that is gone.
	Run("Edit.Undo");
	CHECK_EQ(Get<Health>(Part(lamp, "Shade")).Points, 100);
	Run("Edit.Undo");
	CHECK_EQ(TextOf(bulb), "warm");
	CHECK_EQ(Get<Everything>(bulb).Number, 9); // What the prefab says now is not undone with it.
	for (int i = 0; i < 4; i++)
		Run("Edit.Redo");
	CHECK_EQ(TextOf(bulb), "red");
	CHECK_EQ(Get<Everything>(bulb).Number, 9);
	for (int i = 0; i < 4; i++)
		Run("Edit.Undo");
	// What was done to a part that is gone is not known any more. It is remembered until somebody wants none of it.
	CHECK_EQ(Changes(lamp), "Added Health");
	const std::string remembered = All();
	Do("Prefab.Revert", R"({"Entity": $1})", {lamp});
	CHECK_EQ(Changes(lamp), "");
	Run("Edit.Undo");
	CHECK_EQ(All(), remembered);
	static_cast<void>(nail);
	while (Editor->GetHistory().Position() > 0)
		Run("Edit.Undo");
	CHECK_EQ(Tree(), "");
}

TEST_CASE_FIXTURE(PrefabFixture, "What another program saves arrives by itself, in however many files")
{
	const std::string lamp = MakeLamp(), prefab = MakePrefab(lamp, "Lamp"), bulb = Part(lamp, "Bulb");
	AssetDatabase& assets = Editor->Assets();
	const auto scriptAt = [](int i) { return std::format("Scripts/Script {}.lua", i); };
	const auto load = [&](int i) { return *assets.Load<Script>(assets.FindFile(scriptAt(i))->Id); };
	std::vector<std::shared_ptr<const Script>> used; // Or they would be read anew anyway.
	for (int i = 0; i < 10; i++)
	{
		Run("Script.Create", std::format(R"({{"Path": "{}"}})", scriptAt(i)));
		used.push_back(load(i));
	}
	std::string file = FileOf("Lamp");
	const size_t at = file.find("\"Number\": 7");
	REQUIRE_NE(at, std::string::npos);
	REQUIRE(WriteTextFile(Game / "Prefabs/Lamp.prefab", file.replace(at, 11, "\"Number\": 9")).IsOk());
	for (const int i : {0, 9})
		REQUIRE(WriteTextFile(Game / PathFromUtf8(scriptAt(i)), "return {} -- Another.").IsOk());
	std::this_thread::sleep_for(std::chrono::milliseconds(150)); // Until they have come to rest.
	for (int i = 0; i < 3; i++)
		Editor->Poll();
	CHECK_EQ(Get<Everything>(bulb).Number, 9);
	for (const int i : {0, 9})
		CHECK_EQ(load(i)->Text, "return {} -- Another.");
	static_cast<void>(prefab);
}

TEST_CASE_FIXTURE(PrefabFixture, "Several steps with prefabs can be one, or none")
{
	const std::string lamp = MakeLamp(), prefab = MakePrefab(lamp, "Lamp");
	SetText(Part(lamp, "Bulb"), "red");
	const std::string before = All(), file = FileOf("Lamp");
	const size_t steps = Editor->GetHistory().Position();
	const auto change = [&]
	{
		Run("Edit.BeginGroup", R"({"Label": "Much"})");
		const std::string other = Place(prefab, "Other");
		SetText(Part(other, "Bulb"), "blue");
		Do("Prefab.Apply", R"({"Entity": $1})", {other});
		Do("Entity.Delete", R"({"Entities": [$1]})", {Part(lamp, "Screw")});
		Do("Prefab.Unpack", R"({"Entity": $1})", {other});
		SetText(Part(other, "Bulb"), "green");
	};
	change();
	Run("Edit.CancelGroup");
	CHECK_EQ(All(), before);
	CHECK_EQ(FileOf("Lamp"), file);
	CHECK_EQ(Editor->GetHistory().Position(), steps);

	change();
	Run("Edit.EndGroup");
	CHECK_EQ(Editor->GetHistory().Position(), steps + 1);
	CHECK_EQ(Tree(), "Lamp(Bulb Shade) Other(Bulb Shade(Screw))");
	const std::string after = All(), changed = FileOf("Lamp");
	CHECK_NE(changed, file);
	Run("Edit.Undo");
	CHECK_EQ(All(), before);
	CHECK_EQ(FileOf("Lamp"), file);
	Run("Edit.Redo");
	CHECK_EQ(All(), after);
	CHECK_EQ(FileOf("Lamp"), changed);
}

TEST_CASE_FIXTURE(PrefabFixture, "What copies are is told, and a prefab that is gone")
{
	const std::string lamp = MakeLamp(), prefab = MakePrefab(lamp, "Lamp"), bulb = Part(lamp, "Bulb");
	const Json read = Run("Entity.Read", With(R"({"Entities": [$1, $2]})", {lamp, bulb}));
	for (const Json& entity : read.Find("Entities")->AsArray())
	{
		CHECK_EQ(entity.Find("Copy")->Find("Entity")->AsString(), lamp);
		CHECK_EQ(entity.Find("Copy")->Find("Prefab")->AsString(), prefab);
	}
	const Json found = Run("Entity.Find");
	CHECK_EQ(found.Find("Entities")->AsArray()[0].Find("Prefab")->AsString(), prefab);
	CHECK_FALSE(found.Find("Entities")->AsArray()[1].Find("Prefab"));
	CHECK_EQ(Run("Asset.List", R"({"Kind": "Prefab"})").Find("Count")->AsInteger(), 1);

	SetText(bulb, "red");
	const std::string before = All();
	std::filesystem::remove(Game / "Prefabs/Lamp.prefab");
	Run("Asset.Refresh");
	CHECK_EQ(All(), before); // As long as it is open, nothing is lost.
	for (const char* const command : {"Prefab.Revert", "Prefab.Apply"})
	{
		CHECK_NE(FailureOf(command, With(R"({"Entity": $1})", {lamp})).find("the prefab of \"Lamp\" cannot be read"),
			std::string::npos);
		CHECK_EQ(All(), before);
	}
	Do("Prefab.Unpack", R"({"Entity": $1})", {lamp}); // For this it is enough to know what it had.
	CHECK_EQ(Tree(), "Lamp(Bulb Shade(Screw))");
	CHECK_EQ(TextOf(bulb), "red");
	Run("Edit.Undo");
	CHECK_EQ(All(), before);
	Do("Entity.Delete", R"({"Entities": [$1]})", {lamp});
	Run("Edit.Undo");
	CHECK_EQ(All(), before);
	Do("Entity.Duplicate", R"({"Entities": [$1]})", {lamp});
	CHECK_EQ(Tree(), "Lamp(Bulb Shade(Screw)) Lamp 2(Bulb Shade(Screw))");
	Run("Edit.Undo");
	Run("Scene.Save", R"({"Path": "Main.scene"})");
	const Json opened = Run("Scene.Open", R"({"Path": "Main.scene"})");
	CHECK_EQ(opened.Find("Problems")->AsArray().size(), 1);
	CHECK_EQ(Tree(), "Lamp");
	CHECK_NE(
		FailureOf("Prefab.Unpack", With(R"({"Entity": $1})", {lamp})).find("the prefab of \"Lamp\" cannot be read"),
		std::string::npos);
	Do("Entity.Delete", R"({"Entities": [$1]})", {lamp});
	Run("Edit.Undo");
	CHECK_NE(Text().find("\"red\""), std::string::npos);
}

TEST_CASE_FIXTURE(PrefabFixture, "Scripts and their values are a copy's own one by one")
{
	const auto script = [&](const char* name)
	{
		return Run("Script.Create", std::format(R"({{"Path": "Scripts/{}.lua",
			"Text": "local It = {{Values = {{ {{\"Rate\", 2}}, {{\"Word\", \"\"}}, {{\"Depth\", 1}} }}}}\nreturn It\n"}})",
										name))
			.Find("Asset")
			->AsString();
	};
	const std::string flicker = script("Flicker"), hum = script("Hum"), lamp = MakeLamp();
	const auto attach = [&](const std::string& entity, const std::string& which, const char* values)
	{
		Do("Script.Attach", std::format(R"({{"Entities": [$1], "Script": $2, "Values": {}}})", values),
			{entity, which});
	};
	const auto set = [&](const std::string& entity, const std::string& which, const char* values)
	{
		Do("Script.SetValues", std::format(R"({{"Entities": [$1], "Script": $2, "Values": {}}})", values),
			{entity, which});
	};
	const auto values = [&](const std::string& entity)
	{
		std::string all;
		for (const ScriptUse& use : Get<Scripts>(entity).List)
		{
			all += (all.empty() ? "" : " ") + Editor->Assets().Find(use.Script)->Name;
			for (const ScriptValue& value : use.Values)
				all += " " + value.Name + "=" + WriteJson(value.Value, JsonStyle::Compact);
		}
		return all;
	};
	attach(lamp, flicker, R"({"Rate": 3})");
	const std::string prefab = MakePrefab(lamp, "Lamp"), other = Place(prefab, "Other");
	set(other, flicker, R"({"Word": "mine"})");
	const std::string path = "List[" + flicker + "]";
	CHECK_EQ(Changes(other), "Value Other Scripts " + path + ".Values[Word]");

	// The others go on following the prefab, also when it gets more of them, and scripts.
	set(lamp, flicker, R"({"Rate": 5, "Depth": 4})");
	attach(lamp, hum, R"({"Rate": 9})");
	Do("Prefab.Apply", R"({"Entity": $1})", {lamp});
	CHECK_EQ(Changes(lamp), "");
	CHECK_EQ(values(other), R"(Flicker Depth=4 Rate=5 Word="mine" Hum Rate=9)");

	// What the script says itself can be a copy's own, where the prefab says something else.
	set(other, flicker, R"({"Rate": 2})");
	CHECK_EQ(
		Changes(other), "Value Other Scripts " + path + ".Values[Rate], Value Other Scripts " + path + ".Values[Word]");
	set(lamp, flicker, R"({"Rate": 6})");
	Do("Prefab.Apply", R"({"Entity": $1})", {lamp});
	CHECK_EQ(values(other), R"(Flicker Depth=4 Word="mine" Hum Rate=9)");
	CHECK_EQ(Reloaded(), Text());
	Run("Scene.Save", R"({"Path": "Main.scene"})");
	Run("Scene.Open", R"({"Path": "Main.scene"})");
	CHECK_EQ(values(other), R"(Flicker Depth=4 Word="mine" Hum Rate=9)");
	Do("Prefab.Revert", R"({"Entity": $1, "Component": "Scripts", "Field": ")" + path + R"(.Values[Rate]"})", {other});
	CHECK_EQ(values(other), R"(Flicker Depth=4 Rate=6 Word="mine" Hum Rate=9)");
	Run("Edit.Undo");
	CHECK_EQ(values(other), R"(Flicker Depth=4 Word="mine" Hum Rate=9)");
	Do("Prefab.Apply", R"({"Entity": $1, "Component": "Scripts", "Field": ")" + path + R"(.Values[Word]"})", {other});
	CHECK_EQ(values(lamp), R"(Flicker Depth=4 Rate=6 Word="mine" Hum Rate=9)");

	// Whole scripts: one less, one more, and another order.
	Do("Script.Detach", R"({"Entities": [$1], "Script": $2})", {lamp, flicker});
	CHECK_EQ(Changes(lamp), "Value Lamp Scripts " + path);
	const std::string third = script("Third");
	attach(lamp, third, "{}");
	CHECK_EQ(Changes(lamp), "Value Lamp Scripts " + path + ", Value Lamp Scripts List[" + third + "]");
	Do("Prefab.Revert", R"({"Entity": $1, "Component": "Scripts", "Field": ")" + path + R"("})", {lamp});
	CHECK_EQ(values(lamp), R"(Flicker Depth=4 Rate=6 Word="mine" Hum Rate=9 Third)");
	Do("Script.Reorder", R"({"Entities": [$1], "Script": $2, "By": -1})", {lamp, third});
	CHECK_EQ(Changes(lamp), "Value Lamp Scripts List");
	CHECK_EQ(Reloaded(), Text());
	Do("Prefab.Apply", R"({"Entity": $1})", {lamp});
	CHECK_EQ(values(other), R"(Flicker Depth=4 Word="mine" Third Hum Rate=9)");
	while (Editor->GetHistory().Position() > 0)
		Run("Edit.Undo");
	while (Editor->GetHistory().CanRedo())
		Run("Edit.Redo");
	CHECK_EQ(values(other), R"(Flicker Depth=4 Word="mine" Third Hum Rate=9)");
}

// Whatever is done: each step can be undone and done again, and the scene and the prefabs come back from their files.
TEST_CASE_FIXTURE(PrefabFixture, "Any number of steps with prefabs can be undone and done again")
{
	std::mt19937 random(3);
	const auto files = [&]
	{
		std::map<std::string, std::string> all;
		for (const AssetEntry* entry : Editor->Assets().All())
			if (entry->Kind == Prefab::s_AssetKind)
				all[entry->Name] = FileOf(entry->Name);
		return all;
	};
	for (const char* const name : {"One", "Two", "Three"})
		Run("Script.Create", std::format(R"({{"Path": "Scripts/{}.lua",
			"Text": "return {{Values = {{ {{\"Rate\", 2}}, {{\"Word\", \"\"}}, {{\"To\", Kind = \"Entity\"}} }}}}\n"}})",
								 name));
	int names = 0;
	for (int round = 0; round < 6; round++)
	{
		Run("Scene.New", R"({"DiscardChanges": true})");
		MakePrefab(MakeLamp(), "Lamp " + std::to_string(round));
		struct State
		{
			std::string Scene;
			std::map<std::string, std::string> Files;
		};
		std::vector<State> states{{All(), files()}};
		const size_t first = Editor->GetHistory().Position();
		for (int i = 0; i < 60; i++)
		{
			const World& world = Editor->Scene();
			const std::vector<Entity> all = world.InOrder();
			const auto any = [&] { return "\"" + world.IdOf(all[random() % all.size()]).ToText() + "\""; };
			std::vector<std::string> prefabs;
			for (const AssetEntry* entry : Editor->Assets().All())
				if (entry->Kind == Prefab::s_AssetKind)
					prefabs.push_back("\"" + entry->Id.ToText() + "\"");
			const std::string name = "N" + std::to_string(names++);
			const int value = static_cast<int>(random() % 100);
			const auto someScript = [&] { return std::array{"One", "Two", "Three"}[random() % 3]; };
			std::pair<std::string, std::string> run;
			switch (all.empty() ? 0 : random() % 20)
			{
			case 0:
			case 1:
				run = {"Entity.Create", std::format(R"({{"Name": "{}", "Parent": {}, "Index": {}}})", name,
											all.empty() ? "null" : any(), static_cast<int>(random() % 4) - 1)};
				break;
			case 2:
				run = {"Entity.Rename", std::format(R"({{"Entity": {}, "Name": "{}"}})", any(), name)};
				break;
			case 3:
				run = {"Entity.Delete", std::format(R"({{"Entities": [{}]}})", any())};
				break;
			case 4:
				run = {"Entity.Duplicate", std::format(R"({{"Entities": [{}]}})", any())};
				break;
			case 5:
				run = {"Entity.Reparent", std::format(R"({{"Entities": [{}], "Parent": {}, "Index": {}}})", any(),
											  any(), static_cast<int>(random() % 4) - 1)};
				break;
			case 6:
				run = {"Component.Add", std::format(R"({{"Entities": [{}], "Component": "Everything",
								"Fields": {{"Target": {}, "Text": "{}"}}}})",
											any(), any(), name)};
				break;
			case 7:
				run = {"Component.Set", std::format(R"({{"Entities": [{}], "Component": "Everything",
								"Values": {{"Target": {}, "Text": "{}"}}}})",
											any(), any(), name)};
				break;
			case 8:
				run = {"Component.Set", std::format(R"({{"Entities": [{}], "Component": "Health",
								"Values": {{"Points": {}}}}})",
											any(), value)};
				break;
			case 9:
				run = {random() % 2 ? "Component.Add" : "Component.Remove",
					std::format(R"({{"Entities": [{}], "Component": "Health"}})", any())};
				break;
			case 10:
				run = {"Prefab.Create", std::format(R"({{"Entity": {}, "Path": "Prefabs/{}.prefab"}})", any(), name)};
				break;
			case 11:
			case 12:
				run = {"Prefab.Place", std::format(R"({{"Prefab": {}, "Parent": {}, "Name": "{}"}})",
										   prefabs[random() % prefabs.size()], any(), name)};
				break;
			case 13:
			case 14:
				run = {"Prefab.Apply", std::format(R"({{"Entity": {}}})", any())};
				break;
			case 15:
				run = {"Prefab.Revert", std::format(R"({{"Entity": {}}})", any())};
				break;
			case 16:
				run = {"Prefab.Unpack", std::format(R"({{"Entity": {}}})", any())};
				break;
			case 17:
				run = {random() % 4 ? "Script.Attach" : "Script.Detach",
					std::format(R"({{"Entities": [{}], "Script": "Scripts/{}.lua"}})", any(), someScript())};
				break;
			case 18:
				run = {"Script.SetValues", std::format(R"({{"Entities": [{}], "Script": "Scripts/{}.lua",
								 "Values": {{"Rate": {}, "Word": "{}"}}}})",
											   any(), someScript(), value % 4, value % 3 ? name : "")};
				break;
			case 19:
				run = {"Script.SetValues", std::format(R"({{"Entities": [{}], "Script": "Scripts/{}.lua",
								 "Values": {{"To": {}}}}})",
											   any(), someScript(), value % 4 ? any() : "null")};
				break;
			}
			INFO(round, " ", i, " ", run.first, " ", run.second);
			const size_t position = Editor->GetHistory().Position();
			const Result<Json> result = Editor->Run(run.first, *ReadJson(run.second));
			if (!result)
				REQUIRE_EQ(All(), states.back().Scene);
			REQUIRE_EQ(Reloaded(), Text());
			if (Editor->GetHistory().Position() > position)
				states.push_back({All(), files()});
		}
		const auto isAsThen = [&](size_t i)
		{
			CAPTURE(i);
			CAPTURE(Editor->GetHistory().Steps()[first + i].Label);
			REQUIRE_EQ(All(), states[i].Scene);
			for (const auto& [name, text] : states[i].Files) // A file that was made stays.
				REQUIRE_EQ(FileOf(name), text);
		};
		for (size_t i = states.size() - 1; i-- > 0;)
		{
			Run("Edit.Undo");
			isAsThen(i);
		}
		for (size_t i = 1; i < states.size() - 1; i++)
		{
			Run("Edit.Redo");
			isAsThen(i);
		}
	}
}

TEST_SUITE_END();
