// Prefabs as somebody uses them in the window: made, put into the scene, opened, and what is different about a copy.
#include "Editor/WindowFixture.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Render/Components.h"
#include "Engine/Script/Script.h"
#include "Engine/World/Prefab.h"

#include <doctest/doctest.h>

#include <algorithm>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct PrefabWindowFixture : WindowFixture
{
	PrefabWindowFixture()
	{
		MakeProject();
		Run("Scene.Save", R"({"Path": "Scenes/Yard.scene"})");
		Rest();
	}
	// A lamp with a bulb that shines, and a foot.
	std::string MakeLamp()
	{
		const std::string lamp = Create("Lamp"), bulb = Create("Bulb", lamp);
		Create("Foot", lamp);
		Run("Component.Add", With(R"({"Entities": [$1], "Component": "PointLight"})", {bulb}));
		Rest();
		return lamp;
	}
	std::string MakeLampPrefab() // The scene has one copy of it then, which is selected.
	{
		const std::string lamp = MakeLamp();
		Run("Prefab.Create", With(R"({"Entity": $1, "Path": "Prefabs/Lamp.prefab"})", {lamp}));
		Editor->Select({*EntityId::Parse(lamp)});
		Rest();
		return lamp;
	}
	AssetId LampPrefab() const { return Editor->Assets().FindFile("Prefabs/Lamp.prefab")->Id; }
	std::string Place(const char* name)
	{
		return Run(
			"Prefab.Place", With(std::format(R"({{"Prefab": $1, "Name": "{}"}})", name), {LampPrefab().ToText()}))
			.Find("Entity")
			->AsString();
	}
	std::string PartOf(const std::string& copy, std::string_view name) const
	{
		const World& world = Editor->Scene();
		for (const Entity entity : world.InOrder(Find(copy)))
			if (world.NameOf(entity) == name)
				return world.IdOf(entity).ToText();
		FAIL("there is no " << std::string(name));
		return {};
	}
	void Choose(const std::string& id)
	{
		Editor->Select({*EntityId::Parse(id)});
		Rest();
	}
	float Shine(const std::string& copy) const { return Get<PointLight>(PartOf(copy, "Bulb")).Intensity; }
	void SetShine(const std::string& copy, float value)
	{
		Run("Component.Set",
			With(
				std::format(R"({{"Entities": [$1], "Component": "PointLight", "Values": {{"Intensity": {}}}}})", value),
				{PartOf(copy, "Bulb")}));
		Rest();
	}
	bool IsThere(const char* path) const { return std::filesystem::exists(Folder / "Courtyard" / path); }
	std::string ScenePath() const { return Editor->NameFile(Editor->ScenePath()); }
	const std::string& Remark() { return Shared().LastRemark.Text; }
	// Of the row in Details that this field has.
	ImVec2 BesideOf(const char* row, std::string_view label)
	{
		const ImVec2 at = PlaceOf(row);
		const auto found = std::ranges::find_if(Book.Items(),
			[&](const Ui::ItemBook::Item& item)
			{
				return item.Window == "Details" && item.Label == label && std::abs(item.Place.GetCenter().y - at.y) < 6;
			});
		REQUIRE_MESSAGE(
			found != Book.Items().end(), "There is no ", std::string(label), " but ", Book.ListOf("Details"));
		return found->Place.GetCenter();
	}
};

} // namespace

TEST_SUITE_BEGIN("PrefabWindow");

TEST_CASE_FIXTURE(PrefabWindowFixture, "A prefab is made by the menu, or by dragging something into a folder")
{
	MakeLamp();
	Click("Outliner/Lamp", 1);
	Click("Prefab");
	Rest();
	Click("Make Prefab");
	Rest();
	REQUIRE(IsThere("Prefabs/Lamp.prefab"));
	CHECK(Editor->Scene().LinkOf(Find(Editor->Selected().at(0).ToText())) != nullptr);
	CHECK(Remark() == "\"Lamp\" is a copy of Prefabs/Lamp.prefab now");
	CHECK(Editor->GetHistory().Steps().back().Label == "Make prefab");

	// One that is called the same gets another file.
	Create("Lamp");
	Create("Bench: Oak");
	Rest();
	Drag(PlaceOf("Outliner/Bench: Oak"), PlaceOf("Content Browser/Prefabs"));
	Rest();
	CHECK(IsThere("Prefabs/Bench- Oak.prefab"));
	DoubleClick("Content Browser/Prefabs");
	Rest();
	CHECK(Has("Content Browser/Bench- Oak"));
	const World& world = Editor->Scene();
	const Entity second = world.ChildrenOf(Entity::None)[1];
	REQUIRE(world.NameOf(second) == "Lamp");
	Choose(world.IdOf(second).ToText());
	// Onto the empty place below the files.
	const Ui::ItemBook::Item& file = Item("Content Browser/Lamp");
	const std::string id = world.IdOf(second).ToText();
	const auto rows = [&]
	{
		std::vector<ImVec2> all;
		for (const Ui::ItemBook::Item& item : Book.Items())
			if (item.Window == "Outliner" && item.Label == "Lamp")
				all.push_back(item.Place.GetCenter());
		return all;
	}();
	REQUIRE(rows.size() == 2);
	Drag(rows[1], {file.Place.Max.x + 300, file.Place.GetCenter().y});
	Rest();
	CHECK(IsThere("Prefabs/Lamp 2.prefab"));
	CHECK(world.LinkOf(Find(id)) != nullptr);
}

TEST_CASE_FIXTURE(PrefabWindowFixture, "Copies come from the Content Browser into the scene, or below something in it")
{
	MakeLampPrefab();
	Create("Porch");
	Rest();
	DoubleClick("Content Browser/Prefabs");
	Rest();
	const ImVec2 lamp = PlaceOf("Content Browser/Lamp");
	Drag(lamp, PlaceOf("Outliner/Porch"));
	Rest();
	CHECK(Tree() == "Lamp(Bulb Foot) Porch(Lamp 2(Bulb Foot))");
	CHECK(Editor->Scene().NameOf(Editor->Scene().Find(Editor->Selected().at(0))) == "Lamp 2");
	Drag(lamp, PlaceOf("Viewport/picture"));
	Rest();
	CHECK(Tree() == "Lamp(Bulb Foot) Porch(Lamp 2(Bulb Foot)) Lamp 3(Bulb Foot)");
	Drag(lamp, PlaceOf("Outliner/below"));
	Rest();
	CHECK(Tree() == "Lamp(Bulb Foot) Porch(Lamp 2(Bulb Foot)) Lamp 3(Bulb Foot) Lamp 4(Bulb Foot)");
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK(Tree() == "Lamp(Bulb Foot) Porch(Lamp 2(Bulb Foot)) Lamp 3(Bulb Foot)");

	// Its file in Details knows all of them.
	Click("Content Browser/Lamp");
	Rest();
	Click("Details/copies");
	Rest();
	CHECK(Editor->Selected().size() == 3);
}

TEST_CASE_FIXTURE(PrefabWindowFixture, "A prefab is opened in place of the scene, and one comes back to where one was")
{
	const std::string lamp = MakeLampPrefab(), other = Place("Other");
	Run("Scene.Save");
	Editor->View().Position = {3, 4, 5};
	Rest();
	Choose(lamp);
	Click("Details/Open");
	Rest();
	CHECK(ScenePath() == "Prefabs/Lamp.prefab");
	CHECK(Editor->OpenPrefab() == LampPrefab());
	CHECK(Shared().Known()->LastScene == "Scenes/Yard.scene");
	CHECK(Editor->View().Position != vec3(3, 4, 5));
	CHECK(Has("Outliner/Foot")); // It is open.
	RenderScene shown;
	Editor->GatherShown(shown);
	CHECK(std::ranges::count(shown.Lights, RenderLight::LightKind::Sun, &RenderLight::Kind) == 1); // Beside its bulb.

	// What is made now belongs to it.
	Click("Outliner/Foot");
	Press(ImGuiMod_Shift | ImGuiKey_A);
	Rest();
	Type("cube");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK(Tree() == "Lamp(Bulb Foot Cube)");
	Click("Outliner/Bulb");
	SetShine(Editor->Scene().IdOf(Editor->Scene().ChildrenOf(Entity::None)[0]).ToText(), 7);

	Click("Viewport/back to scene");
	Rest();
	REQUIRE(ImGui::GetTopMostPopupModal());
	Press(ImGuiKey_Enter); // Save.
	Rest();
	CHECK(ScenePath() == "Scenes/Yard.scene");
	CHECK(Editor->View().Position == vec3(3, 4, 5));
	CHECK_FALSE(Has("Viewport/back to scene"));
	CHECK(Tree() == "Lamp(Bulb Foot Cube) Other(Bulb Foot Cube)");
	CHECK(Shine(lamp) == 7);
	CHECK(Shine(other) == 7);
	CHECK_FALSE(Editor->IsModified());

	// By its file as well.
	DoubleClick("Content Browser/Prefabs");
	for (int i = 0; i < 4; i++) // Or it would be the third and fourth click at one place.
		Rest();
	DoubleClick("Content Browser/Lamp");
	Rest();
	CHECK(ScenePath() == "Prefabs/Lamp.prefab");
}

TEST_CASE_FIXTURE(PrefabWindowFixture, "What is different about a copy is marked, taken back and put into the prefab")
{
	const std::string lamp = MakeLampPrefab(), other = Place("Other");
	const float before = Shine(lamp);
	SetShine(lamp, 9);
	Choose(PartOf(lamp, "Bulb"));
	CHECK(Has("Details/changes"));
	ClickAt(BesideOf("Details/Intensity", "##reset"));
	Rest();
	CHECK(Shine(lamp) == before);
	CHECK(Editor->GetHistory().Steps().back().Label.starts_with("Revert"));

	SetShine(lamp, 9);
	Click("Details/Intensity", 1);
	Rest();
	Click("Apply to the Prefab");
	Rest();
	CHECK(Shine(other) == 9);

	// The list has all of the copy, whichever part of it is selected.
	SetShine(lamp, 5);
	Run("Entity.Rename", With(R"({"Entity": $1, "Name": "Base"})", {PartOf(lamp, "Foot")}));
	Rest();
	Choose(lamp);
	Click("Details/changes");
	Rest();
	std::vector<std::string> buttons;
	for (const Ui::ItemBook::Item& item : Book.Items())
		if (item.Label == "##apply")
			buttons.push_back(item.Window);
	REQUIRE(buttons.size() == 2);
	Click("##apply"); // The last one: the name.
	Rest();
	CHECK(PartOf(other, "Base") != "");
	CHECK(Shine(other) == 9);
	Rest();
	if (!Has("Revert All"))
		Click("Details/changes");
	Rest();
	Click("Revert All");
	Rest();
	CHECK(Shine(lamp) == 9);
	CHECK(Run("Prefab.Changes", With(R"({"Entity": $1})", {lamp})).Find("Changes")->AsArray().empty());

	// A part leads to the whole of it.
	Choose(PartOf(lamp, "Bulb"));
	Click("Details/name");
	Rest();
	CHECK(Editor->Selected().at(0).ToText() == lamp);
}

TEST_CASE_FIXTURE(PrefabWindowFixture, "Values of a script are marked and taken back one by one")
{
	Run("Script.Create", WriteJson(Json::MakeObject({{"Path", "Scripts/Flicker.lua"},
							 {"Text", "return {Values = { {\"Rate\", 2}, {\"Depth\", 1} }}\n"}})));
	Run("Script.Create",
		WriteJson(Json::MakeObject({{"Path", "Scripts/Hum.lua"}, {"Text", "return {Values = { {\"Loud\", 2} }}\n"}})));
	const std::string lamp = MakeLamp();
	Run("Script.Attach", With(R"({"Entities": [$1], "Script": "Scripts/Flicker.lua", "Values": {"Rate": 5}})", {lamp}));
	Run("Prefab.Create", With(R"({"Entity": $1, "Path": "Prefabs/Lamp.prefab"})", {lamp}));
	const std::string other = Place("Other");
	const auto valueOf = [&](const std::string& id, const char* name)
	{
		const ScriptValue* const value = Get<Scripts>(id).List.at(0).Find(name);
		return value ? value->Value.AsReal() : -1;
	};
	const auto marks = [&]
	{
		return std::ranges::count_if(Book.Items(),
			[](const Ui::ItemBook::Item& item) { return item.Window == "Details" && item.Label == "##reset"; });
	};
	Choose(other);
	CHECK(marks() == 0); // Five is what the prefab says, though not the script.
	Run("Script.SetValues",
		With(R"({"Entities": [$1], "Script": "Scripts/Flicker.lua", "Values": {"Rate": 7, "Depth": 3}})", {other}));
	Run("Script.Attach", With(R"({"Entities": [$1], "Script": "Scripts/Hum.lua", "Values": {"Loud": 3}})", {other}));
	Rest();
	CHECK(marks() == 3); // That of a script the prefab does not have goes back to what the script says.
	ClickAt(BesideOf("Details/Rate", "##reset"));
	Rest();
	CHECK(valueOf(other, "Rate") == 5);
	CHECK(valueOf(other, "Depth") == 3);
	Click("Details/Depth", 1);
	Rest();
	Click("Apply to the Prefab");
	Rest();
	CHECK(valueOf(lamp, "Depth") == 3);
	CHECK(marks() == 1);

	Click("Details/script Flicker", 1);
	Rest();
	CHECK_FALSE(Item("Apply to the Prefab").IsEnabled);
	Press(ImGuiKey_Escape);
	Rest();
	Click("Details/changes");
	Rest();
	Click("##apply");
	Rest();
	CHECK(Get<Scripts>(lamp).List.size() == 2);
	CHECK(Run("Prefab.Changes", With(R"({"Entity": $1})", {other})).Find("Changes")->AsArray().empty());
}

TEST_CASE_FIXTURE(PrefabWindowFixture, "Components that a copy has more or less than its prefab")
{
	const std::string lamp = MakeLampPrefab(), other = Place("Other");
	const std::string bulb = PartOf(lamp, "Bulb"), otherBulb = PartOf(other, "Bulb");
	const World& world = Editor->Scene();
	Run("Component.Remove", With(R"({"Entities": [$1], "Component": "PointLight"})", {bulb}));
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "SpotLight"})", {bulb}));
	Choose(bulb);
	Click("Details/Put It Back");
	Rest();
	CHECK(world.Has<PointLight>(Find(bulb)));
	CHECK_FALSE(Has("Details/Put It Back"));
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	Click("Details/Remove from the Prefab");
	Rest();
	CHECK_FALSE(world.Has<PointLight>(Find(otherBulb)));
	CHECK_FALSE(world.Has<SpotLight>(Find(otherBulb)));
	CHECK(world.Has<SpotLight>(Find(bulb)));
}

TEST_CASE_FIXTURE(PrefabWindowFixture, "A copy whose prefab is gone says so, and stays")
{
	const std::string lamp = MakeLampPrefab();
	Run("Scene.Save");
	const std::filesystem::path file = Folder / "Courtyard/Prefabs/Lamp.prefab", away = Folder / "Lamp.prefab";
	std::filesystem::rename(file, away);
	Run("Asset.Refresh");
	Run("Scene.Open", R"({"Path": "Scenes/Yard.scene"})");
	Choose(lamp);
	CHECK(Tree() == "Lamp");
	CHECK_FALSE(Item("Details/changes").IsEnabled);
	CHECK_FALSE(Item("Details/Open").IsEnabled);
	CHECK(Ui::KindOfEntity(Editor->Scene(), Find(lamp)) == "Missing Prefab");
	std::filesystem::rename(away, file);
	Run("Asset.Refresh");
	Rest();
	CHECK(Tree() == "Lamp(Bulb Foot)");
	CHECK(Item("Details/changes").IsEnabled);
}

TEST_SUITE_END();
