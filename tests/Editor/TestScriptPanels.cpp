// Scripts in the editor's window: given to things, their values changed, their files opened and their mistakes found.
#include "Editor/Desktop.h"
#include "Editor/Window/ScriptRows.h"
#include "Editor/WindowFixture.h"
#include "Engine/Core/File.h"
#include "Engine/Script/Script.h"

using namespace Engine;
using namespace Engine::Editor;

namespace
{

constexpr const char* s_Walker = R"(local Walker = {}
Walker.Values = {
	{"Speed", 4, Min = 0, Max = 20, Unit = "m/s", Note = "On the ground"},
	{"Start", Vec3(1, 2, 3)},
	{"CanFly", false},
}
function Walker:Update()
	if self.CanFly then
		error("no wings")
	end
end
return Walker
)";

struct ScriptWindow : WindowFixture
{
	ScriptWindow()
		: WindowFixture(false, {1600, 1300}, 1, MakeEngineSystems())
	{
		MakeProject();
		Make("Scripts/Walker.lua", s_Walker);
		Make("Scripts/Jumper.lua", "return { Values = { {'Height', 2} } }");
		Shared().Dialogs.OpenText = [this](const std::filesystem::path& file, int line)
		{ Opened.push_back(PathToUtf8(file.filename()) + ":" + std::to_string(line)); };
		Rest();
	}
	void Make(const char* path, const char* text)
	{
		Run("Script.Create", WriteJson(Json::MakeObject({{"Path", path}, {"Text", text}})));
	}
	std::string PutThing(const char* name, std::string_view script)
	{
		const std::string id = Create(name);
		if (!script.empty())
			Run("Script.Attach", With(R"({"Entities": [$1], "Script": $2})", {id, std::string(script)}));
		return id;
	}
	const std::vector<ScriptUse>& Of(const std::string& id)
	{
		return Editor->Scene().TryGet<Scripts>(Editor->Scene().Find(*EntityId::Parse(id)))->List;
	}
	// Right of a value's name.
	ImVec2 ValueOf(std::string_view name) const
	{
		const ImRect row = Item(name).Place;
		return {row.Max.x + 60, row.GetCenter().y};
	}
	void TypeInto(ImVec2 at, const char* text)
	{
		ClickAt(at);
		Press(ImGuiMod_Ctrl | ImGuiKey_A);
		Type(text);
		Press(ImGuiKey_Enter);
		Rest();
	}

	std::vector<std::string> Opened; // "Walker.lua:12"
};

} // namespace

TEST_SUITE_BEGIN("ScriptPanels");

TEST_CASE_FIXTURE(ScriptWindow, "What a script wants to be given is changed like the values of a component")
{
	const std::string tree = PutThing("Tree", "Scripts/Walker.lua"), bush = PutThing("Bush", "Scripts/Walker.lua");
	Run("Selection.Set", With(R"({"Entities": [$1]})", {tree}));
	Rest();
	REQUIRE(Has("Details/script Walker"));
	const size_t before = Editor->GetHistory().Steps().size();
	TypeInto(ValueOf("Details/Speed"), "7.5");
	REQUIRE_EQ(Of(tree).at(0).Values.size(), 1);
	CHECK_EQ(Of(tree).at(0).Find("Speed")->Value, Json(7.5));
	CHECK_EQ(Editor->GetHistory().Steps().size(), before + 1);
	Click("Details/##reset"); // What the script says itself is not kept.
	Rest();
	CHECK(Of(tree).at(0).Values.empty());

	TypeInto(ValueOf("Details/Start"), "9"); // One number of a vector.
	CHECK_EQ(Of(tree).at(0).Find("Start")->Value, Json::MakeArray({9, 2, 3}));
	const size_t steps = Editor->GetHistory().Steps().size();
	Drag(ValueOf("Details/Speed"), {ValueOf("Details/Speed").x + 40, ValueOf("Details/Speed").y});
	Rest();
	CHECK(Of(tree).at(0).Find("Speed"));
	CHECK_EQ(Editor->GetHistory().Steps().size(), steps + 1); // However many pictures it took.
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK_FALSE(Of(tree).at(0).Find("Speed"));

	Run("Selection.Set", With(R"({"Entities": [$1, $2]})", {tree, bush}));
	Rest();
	TypeInto(ValueOf("Details/Speed"), "3");
	CHECK_EQ(Of(tree).at(0).Find("Speed")->Value, Json(3));
	CHECK_EQ(Of(bush).at(0).Find("Speed")->Value, Json(3));
	CHECK_EQ(Of(tree).at(0).Find("Start")->Value, Json::MakeArray({9, 2, 3}));
	CHECK_FALSE(Of(bush).at(0).Find("Start"));
}

TEST_CASE_FIXTURE(ScriptWindow, "Scripts are added, switched off, reordered and taken away in Details")
{
	const std::string tree = PutThing("Tree", "Scripts/Walker.lua"), bush = PutThing("Bush", "");
	Run("Selection.Set", With(R"({"Entities": [$1]})", {tree}));
	Rest();
	Click("Details/Add Script");
	Rest();
	CHECK(Has("Jumper"));
	Click("Jumper");
	Rest();
	REQUIRE_EQ(Of(tree).size(), 2);
	CHECK(Has("Details/script Jumper"));
	CHECK(Has("Details/Height"));

	Click("Details/##script is on"); // The last one's.
	Rest();
	CHECK(Of(tree)[0].IsOn);
	CHECK_FALSE(Of(tree)[1].IsOn);
	Click("Details/script Jumper", 1);
	Rest();
	Click("Call It Earlier");
	Rest();
	CHECK_EQ(Editor->Assets().Find(Of(tree)[0].Script)->Name, "Jumper");
	CHECK_FALSE(Of(tree)[0].IsOn);
	Click("Details/script Jumper", 1);
	Rest();
	CHECK_FALSE(Item("Call It Earlier").IsEnabled);
	Click("Remove");
	Rest();
	REQUIRE_EQ(Of(tree).size(), 1);
	CHECK_FALSE(Has("Details/script Jumper"));

	Click("Details/script Walker"); // Folds it.
	Rest();
	CHECK_FALSE(Has("Details/Speed"));
	Click("Details/script Walker");

	// Only what all of them have is shown.
	Run("Selection.Set", With(R"({"Entities": [$1, $2]})", {bush, tree}));
	Rest();
	CHECK_FALSE(Has("Details/script Walker"));
}

TEST_CASE_FIXTURE(ScriptWindow, "A new script is made where it is needed")
{
	const std::string tree = PutThing("Tree", "Scripts/Walker.lua");
	Run("Selection.Set", With(R"({"Entities": [$1]})", {tree}));
	Rest();
	Click("Details/Add Script");
	Rest();
	Type("Sway");
	Rest();
	CHECK_FALSE(Has("Jumper"));
	Click("new script");
	Rest();
	REQUIRE_EQ(Of(tree).size(), 2);
	CHECK_EQ(Editor->Assets().Find(Of(tree)[1].Script)->Path, "Scripts/Sway.lua");
	const std::string text = *ReadTextFile(Folder / "Courtyard/Scripts/Sway.lua");
	CHECK(text.find("local Sway = {}") != std::string::npos);
	CHECK(Has("Details/script Sway"));
}

TEST_CASE_FIXTURE(ScriptWindow, "Scripts open in the user's text editor, with hints for it")
{
	const std::string tree = PutThing("Tree", "Scripts/Walker.lua");
	std::filesystem::remove_all(Folder / "Courtyard/.lua-api");
	Run("Selection.Set", With(R"({"Entities": [$1]})", {tree}));
	Rest();
	Click("Details/##open script");
	CHECK_EQ(Opened, std::vector<std::string>{"Walker.lua:0"});
	CHECK(std::filesystem::exists(Folder / "Courtyard/.lua-api/engine.lua"));
	for (const AssetEntry* entry : Editor->Assets().All())
		if (entry->Name == "Jumper")
			Shared().ShowAsset(entry->Id);
	Rest();
	DoubleClick("Content Browser/Jumper");
	Rest();
	REQUIRE_EQ(Opened.size(), 2);
	CHECK_EQ(Opened[1], "Jumper.lua:0");
	CHECK(Has("Details/Open in Text Editor"));
	CHECK(Has("Details/Height"));
	CHECK_FALSE(Item("Details/Values").Place.GetHeight() == 0);
	CHECK(Editor->GetHistory().Steps().size() == 2); // Looking at one changes nothing.

	Click("Content Browser/Jumper", 1);
	Rest();
	Click("Give to What Is Selected");
	Rest();
	CHECK_EQ(Of(tree).size(), 2);
}

TEST_CASE_FIXTURE(ScriptWindow, "A mistake leads to its line, from Details and from the Output Log")
{
	const std::string tree = PutThing("Tree", "Scripts/Walker.lua");
	Run("Script.SetValues",
		With(R"({"Entities": [$1], "Script": "Scripts/Walker.lua", "Values": {"CanFly": true}})", {tree}));
	Run("Selection.Set", With(R"({"Entities": [$1]})", {tree}));
	Rest();
	CHECK_FALSE(Has("Details/##script stopped"));
	Run("Play.Start", R"({"Paused": true})");
	Run("Play.Step");
	Rest();
	Click("Details/##script stopped"); // Also while nothing can be changed.
	CHECK_EQ(Opened, std::vector<std::string>{"Walker.lua:9"});
	Click("Details/##open script");
	CHECK_EQ(Opened.size(), 2);
	Run("Play.Stop");

	ClickTab("Output Log");
	Rest();
	Click("Output Log/Messages"); // Only what is wrong.
	Rest();
	const ImRect log = Item("Output Log/##clear log").Place;
	const ImVec2 first(log.Min.x - 300, log.Max.y + 20);
	ClickAt(first);
	ClickAt(first);
	REQUIRE_EQ(Opened.size(), 3);
	CHECK_EQ(Opened[2], "Walker.lua:9");
	ClickAt(first, 1);
	Rest();
	CHECK(Item("place 0").Label.starts_with("Open Scripts/Walker.lua, line 9"));
	Click("place 0");
	CHECK_EQ(Opened.size(), 4);

	// One that cannot be read says so at the thing that has it.
	REQUIRE(WriteTextFile(Folder / "Courtyard/Scripts/Walker.lua", "local Walker = {}\n\nlocal = 3\nreturn Walker"));
	Run("Asset.Refresh");
	Rest();
	Click("Details/##script problem 0");
	CHECK_EQ(Opened.back(), "Walker.lua:3");
	CHECK(Has("Details/Speed")); // As it was before the mistake.
}

TEST_CASE_FIXTURE(ScriptWindow, "Places are found in what scripts say")
{
	Make("My Scripts/Old door.lua", "return {}");
	const std::vector<Ui::ScriptPlaceInText> places = Ui::FindScriptPlaces(Editor->Assets(),
		"Scripts/Walker.lua:9: no wings\n    Scripts/Walker.lua:9: Update\n    by My Scripts/Old door.lua:12: Open\n"
		"    Scripts/Gone.lua:4: Update\n    Scripts/Walker.lua: nothing");
	REQUIRE_EQ(places.size(), 2);
	CHECK_EQ(places[0].Path, "Scripts/Walker.lua");
	CHECK_EQ(places[0].Line, 9);
	CHECK_EQ(places[1].Path, "My Scripts/Old door.lua");
	CHECK_EQ(places[1].Line, 12);
	CHECK(Ui::FindScriptPlaces(Editor->Assets(), "").empty());
}

TEST_CASE("Text editors are told the line in their own ways")
{
	const auto told = [](const char* program)
	{ return TextEditorArguments(program, "C:/My Game/Scripts/Door.lua", 12, "C:/My Game"); };
	CHECK_EQ(told("C:/Programs/Code.exe"), R"("C:/My Game" --goto "C:/My Game/Scripts/Door.lua:12")");
	CHECK_EQ(told("C:/Programs/codeblocks.exe"), R"("C:/My Game/Scripts/Door.lua")"); // Another program.
	CHECK_EQ(told("C:/Programs/notepad++.exe"), R"(-n12 "C:/My Game/Scripts/Door.lua")");
	CHECK_EQ(told("C:/Programs/sublime_text.exe"), R"("C:/My Game/Scripts/Door.lua:12")");
	CHECK_EQ(told("C:/Windows/notepad.exe"), R"("C:/My Game/Scripts/Door.lua")");
	CHECK_EQ(TextEditorArguments("notepad++.exe", "Door.lua", 0, ""), R"(-n1 "Door.lua")");
#ifdef _WIN32
	CHECK(std::filesystem::exists(FindTextEditor()));
#endif
}

TEST_SUITE_END();
