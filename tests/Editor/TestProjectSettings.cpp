// The window with the settings of the project: every page of it, and binding a control by pressing it.
#include "Editor/WindowFixture.h"
#include "Engine/Game/Project.h"

#include <algorithm>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

InputEvent Pressed(InputControl control, float value = 1)
{
	return {.Control = control, .Value = value};
}

struct SettingsWindow : WindowFixture
{
	explicit SettingsWindow(PluginFolders plugins = {})
		: WindowFixture(false, {1600, 900}, 1, MakeEngineSystems(), std::move(plugins))
	{
		MakeProject();
		Run("Project.Set", R"({"Values": {"Input.Actions": [
			{"Name": "Jump", "Bindings": [{"Control": "Space"}]}, {"Name": "Move", "Kind": "Vector"}]}})");
		Open();
	}

	void Open()
	{
		Click("Edit");
		Click("Project Settings");
		Rest();
	}
	void Turn(const std::string& page) // To this one.
	{
		Click(In(page + "##page"));
		Rest();
	}
	static std::string In(const std::string& item) { return "Project Settings/" + item; }
	const ProjectSettings& Now() const { return *Editor->Project(); }
	const InputAction& Action(size_t index) const { return Now().Input.Actions.at(index); }
	void Write(const std::string& field, const char* text) { WriteAt(PlaceOf(In(field)), text); }
	void WriteRow(const std::string& path, const char* text) // Of a described struct: its field is beside its name.
	{
		const ImRect name = Item(In(path)).Place;
		WriteAt({name.Max.x + 40, name.GetCenter().y}, text);
	}
	void WriteAt(ImVec2 field, const char* text)
	{
		ClickAt(field);
		Press(ImGuiMod_Ctrl | ImGuiKey_A);
		Type(text);
		Press(ImGuiKey_Enter);
		Rest();
	}
	void Choose(const std::string& field, const char* choice)
	{
		Click(In(field));
		Rest();
		Click(choice);
		Rest();
	}
	void Tell(const std::vector<InputEvent>& events) // As the window does, before each picture.
	{
		Window->SendToGame(events, vec2(1));
		Rest();
	}
	void Undo()
	{
		Run("Edit.Undo");
		Rest();
	}
};

} // namespace

TEST_SUITE_BEGIN("ProjectSettings");

TEST_CASE("The settings are there with a project only")
{
	WindowFixture window;
	const Ui::ActionTable& actions = window.Shared().Actions;
	CHECK_FALSE(actions.Can(Ui::ActionId::ProjectSettings));
	window.MakeProject();
	CHECK(actions.Can(Ui::ActionId::ProjectSettings));
	actions.Run(Ui::ActionId::ProjectSettings);
	window.Rest();
	CHECK(window.Has("Project Settings/##project name"));
	actions.Run(Ui::ActionId::ProjectSettings);
	window.Rest();
	CHECK_FALSE(window.Has("Project Settings/##project name"));
}

TEST_CASE_FIXTURE(SettingsWindow, "What the game is called and begins with is set, undone and saved")
{
	Run("Scene.Save", R"({"Path": "Scenes/Yard.scene"})");
	Click(In("Game##page"));
	Shared().Actions.Run(Ui::ActionId::ProjectSettings);
	Rest();
	Shared().Actions.Run(Ui::ActionId::ProjectSettings); // Now it knows of the scene.
	Rest();

	Write("##project name", "Harbour");
	CHECK_EQ(Now().Name, "Harbour");
	Choose("##start scene", "##Combo_00/Scenes/Yard.scene");
	CHECK_EQ(Now().StartScene, "Scenes/Yard.scene");
	Write("##steps per second", "120");
	CHECK_EQ(Now().StepsPerSecond, 120);
	Write("##project name", ""); // It needs one.
	CHECK_EQ(Now().Name, "Harbour");
	Undo();
	CHECK_EQ(Now().StepsPerSecond, 60);
	CHECK_EQ(Now().Name, "Harbour"); // Each was a step of its own.

	REQUIRE(Editor->IsProjectModified());
	Click(In("Save Settings"));
	CHECK_FALSE(Editor->IsProjectModified());
	const Result<ProjectSettings> saved = LoadProjectFile(Editor->ProjectFolder() / s_ProjectFileName);
	REQUIRE(saved);
	CHECK_EQ(saved->Name, "Harbour");
	CHECK_EQ(saved->StartScene, "Scenes/Yard.scene");

	Choose("##start scene", "None");
	CHECK(Now().StartScene.empty());
}

TEST_CASE_FIXTURE(SettingsWindow, "Actions are added, named, turned into another kind and taken out")
{
	Turn("Input");
	Click(In("Add Action"));
	Rest();
	REQUIRE_EQ(Now().Input.Actions.size(), 3);
	CHECK_EQ(Action(2).Name, "Action");
	CHECK(Has(In("action 2 add"))); // It is unfolded, and stays so with another name.
	Write("##action 2 name", "Throttle");
	CHECK_EQ(Action(2).Name, "Throttle");
	CHECK(Has(In("action 2 add")));
	Write("##action 2 name", "Jump"); // There is one.
	CHECK_EQ(Action(2).Name, "Throttle");
	CHECK(Has(In("action 2 add")));
	Choose("##action 2 kind", "Axis");
	CHECK(Action(2).Kind == ActionKind::Axis);
	Click(In("##action 0 remove"));
	Rest();
	REQUIRE_EQ(Now().Input.Actions.size(), 2);
	CHECK_EQ(Action(0).Name, "Move");
	Undo();
	CHECK_EQ(Action(0).Name, "Jump");
}

TEST_CASE_FIXTURE(SettingsWindow, "Players and rebinding are part of the project input settings")
{
	Turn("Input");
	Click(In("Players and Rebinding"));
	Rest();
	CHECK(Has(In("Back to Actions")));
	Run("Project.Set", R"({"Values":{"Input.Players":2,"Input.Assignment":"Join",
		"Input.Actions[0].Rules.BlockedCategories":["GamepadDPad"]}})");
	CHECK_EQ(Now().Input.Players, 2);
	CHECK(Now().Input.Assignment == AssignmentMode::Join);
	CHECK(Action(0).Rules.BlockedCategories == std::vector<InputCategory>{InputCategory::GamepadDPad});
	Undo();
	CHECK_EQ(Now().Input.Players, 1);
	Click(In("Back to Actions"));
	Rest();
	CHECK(Has(In("Add Action")));
}

TEST_CASE_FIXTURE(SettingsWindow, "What is pressed is bound")
{
	Turn("Input");
	Click(In("##action 0"));
	Rest();
	SUBCASE("In the place of another")
	{
		Tell({Pressed(InputControl::K)}); // Nobody asked.
		Click(In("action 0 binding 0"));
		Rest();
		REQUIRE(Has("Cancel"));
		// A mouse that moves, a stick that is not quite at rest and a key that is let go are not meant.
		Tell({{}, Pressed(InputControl::MouseX, 4), Pressed(InputControl::GamepadLeftX, 0.2f),
			Pressed(InputControl::E, 0)});
		REQUIRE(Has("Cancel"));
		CHECK(Action(0).Bindings.at(0).Control == InputControl::Space);
		Tell({Pressed(InputControl::GamepadSouth)});
		CHECK_FALSE(Has("Cancel"));
		REQUIRE_EQ(Action(0).Bindings.size(), 1);
		CHECK(Action(0).Bindings[0].Control == InputControl::GamepadSouth);
		Tell({Pressed(InputControl::K)});
		CHECK(Action(0).Bindings[0].Control == InputControl::GamepadSouth);
	}
	SUBCASE("Beside the others, and no action of the editor hears of it")
	{
		Create("Bench");
		Shared().Actions.Run(Ui::ActionId::SelectAll);
		Click(In("action 0 add"));
		Rest();
		Interface.MakeCurrent();
		ImGui::GetIO().AddKeyEvent(ImGuiKey_Delete, true);
		Tell({Pressed(InputControl::Delete)});
		ImGui::GetIO().AddKeyEvent(ImGuiKey_Delete, false);
		Rest();
		REQUIRE_EQ(Action(0).Bindings.size(), 2);
		CHECK(Action(0).Bindings[1].Control == InputControl::Delete);
		CHECK_EQ(Editor->Scene().Outline().size(), 1);
		Press(ImGuiKey_Delete); // Nor of what is pressed in this window later.
		CHECK_EQ(Editor->Scene().Outline().size(), 1);
	}
	SUBCASE("Esc and Cancel leave it as it was")
	{
		Click(In("action 0 add"));
		Rest();
		Window->SendToGame({Pressed(InputControl::Escape)}, vec2(1));
		Press(ImGuiKey_Escape);
		Rest();
		CHECK_FALSE(Has("Cancel"));
		Click(In("action 0 add"));
		Rest();
		MoveTo(PlaceOf("Cancel"));
		Window->SendToGame({Pressed(InputControl::MouseLeft)}, vec2(1));
		Click("Cancel");
		Rest();
		CHECK_FALSE(Has("Cancel"));
		CHECK_EQ(Action(0).Bindings.size(), 1);
		CHECK(Has(In("##project name")) == false); // The window is still at its page.
		CHECK(Has(In("action 0 add")));
	}
	SUBCASE("Or chosen from the list")
	{
		Click(In("##action 0 add from list"));
		Rest();
		Type("mouse left");
		Rest();
		CHECK_FALSE(Has("control Space"));
		Click("control MouseLeft");
		Rest();
		REQUIRE_EQ(Action(0).Bindings.size(), 2);
		CHECK(Action(0).Bindings[1].Control == InputControl::MouseLeft);
		Click(In("##action 0 binding 0 remove"));
		Rest();
		REQUIRE_EQ(Action(0).Bindings.size(), 1);
		CHECK(Action(0).Bindings[0].Control == InputControl::MouseLeft);
	}
}

TEST_CASE_FIXTURE(SettingsWindow, "Where a key of a vector points, and how much a stick counts, is changed in its row")
{
	Turn("Input");
	Click(In("##action 1"));
	Rest();
	for (const InputControl control : {InputControl::W, InputControl::GamepadLeftY})
	{
		Click(In("action 1 add"));
		Rest();
		Tell({Pressed(control)});
	}
	REQUIRE_EQ(Action(1).Bindings.size(), 2);
	CHECK(Action(1).Bindings[0].Part == ActionPart::Y);
	CHECK(Action(1).Bindings[1].Part == ActionPart::Y);
	Choose("##action 1 binding 0 way", "Left");
	CHECK(Action(1).Bindings[0].Part == ActionPart::X);
	CHECK_EQ(Action(1).Bindings[0].Scale, -1);
	Write("##action 1 binding 0 scale", "0.5"); // It stays to the left.
	CHECK_EQ(Action(1).Bindings[0].Scale, -0.5f);
	Choose("##action 1 binding 1 way", "Sideways");
	CHECK(Action(1).Bindings[1].Part == ActionPart::X);
	Write("##action 1 binding 1 scale", "0.5");
	CHECK_EQ(Action(1).Bindings[1].Scale, 0.5f);
	Write("##action 1 dead zone", "0.3");
	CHECK_EQ(Action(1).DeadZone, 0.3f);

	// What is dragged is one step.
	const ImVec2 at = PlaceOf(In("##action 1 dead zone"));
	Drag(at, {at.x + 40, at.y});
	CHECK_GT(Action(1).DeadZone, 0.3f);
	Undo();
	CHECK_EQ(Action(1).DeadZone, 0.3f);
}

TEST_CASE("A control is bound the way that it is most likely meant")
{
	InputAction walk{.Name = "Walk", .Kind = ActionKind::Vector};
	const auto add = [](InputAction& action, InputControl control, float value = 1)
	{
		action.Bindings.push_back(Ui::BindingFor(action, nullptr, control, value));
		return action.Bindings.back();
	};
	for (const auto& [control, part, scale] :
		{std::tuple(InputControl::D, ActionPart::X, 1.0f), {InputControl::A, ActionPart::X, -1.0f},
			{InputControl::Up, ActionPart::Y, 1.0f}, {InputControl::GamepadDown, ActionPart::Y, -1.0f},
			{InputControl::GamepadRightY, ActionPart::Y, 1.0f}, {InputControl::MouseX, ActionPart::X, 1.0f}})
	{
		const InputBinding made = add(walk, control, -1);
		CHECK(made.Control == control);
		CHECK(made.Part == part);
		CHECK_EQ(made.Scale, scale);
	}
	// Keys that say nothing about it: up, left, down and right in turn.
	InputAction other{.Name = "Other", .Kind = ActionKind::Vector};
	add(other, InputControl::I);
	add(other, InputControl::J);
	CHECK(other.Bindings[0].Part == ActionPart::Y);
	CHECK(other.Bindings[1].Part == ActionPart::X);
	CHECK_EQ(other.Bindings[1].Scale, -1);
	// Another key for the same.
	InputBinding again = Ui::BindingFor(other, &other.Bindings[1], InputControl::W, 1);
	CHECK(again.Part == ActionPart::X);
	CHECK_EQ(again.Scale, -1);

	InputAction throttle{.Name = "Throttle", .Kind = ActionKind::Axis};
	CHECK_EQ(add(throttle, InputControl::E).Scale, 1);
	CHECK_EQ(add(throttle, InputControl::Q).Scale, -1);
	CHECK_EQ(add(throttle, InputControl::S).Scale, -1);
	CHECK(throttle.Bindings[2].Part == ActionPart::X);
	// A stick as a button counts on the side to which it was pushed.
	InputAction duck{.Name = "Duck"};
	CHECK_EQ(add(duck, InputControl::GamepadLeftY, -0.9f).Scale, -1);
	CHECK_EQ(Ui::BindingFor(duck, &duck.Bindings[0], InputControl::LeftControl, 1).Scale, 1);

	CHECK_EQ(Ui::NameOfControl(InputControl::Digit4), "4");
	CHECK_EQ(Ui::NameOfControl(InputControl::Keypad4), "Keypad 4");
	CHECK_EQ(Ui::NameOfControl(InputControl::F11), "F11");
	CHECK_EQ(Ui::NameOfControl(InputControl::GamepadLeftBumper), "Gamepad Left Bumper");
}

TEST_CASE_FIXTURE(SettingsWindow, "Collision layers say what passes through what")
{
	Turn("Collision Layers");
	for (const char* name : {"Player", "Enemy"})
	{
		Click(In("Add Layer"));
		Rest();
		Write("##layer " + std::to_string(Now().CollisionLayers.size() - 1) + " name", name);
	}
	REQUIRE_EQ(Now().CollisionLayers.size(), 2);
	Click(In("##layer 1 meets 0"));
	Rest();
	CHECK_EQ(Now().CollisionLayers[1].Ignores, std::vector<std::string>{"Player"});
	Write("##layer 0 name", "Hero"); // The other one follows.
	CHECK_EQ(Now().CollisionLayers[1].Ignores, std::vector<std::string>{"Hero"});
	Click(In("##layer 0 meets 1")); // Seen from the other side it is the same.
	Rest();
	CHECK(Now().CollisionLayers[0].Ignores.empty());
	CHECK(Now().CollisionLayers[1].Ignores.empty());
	Click(In("##layer 0 meets 0"));
	Rest();
	CHECK_EQ(Now().CollisionLayers[0].Ignores, std::vector<std::string>{"Hero"});
	Click(In("##layer 1 meets 0"));
	Rest();
	Click(In("##layer 0 remove"));
	Rest();
	REQUIRE_EQ(Now().CollisionLayers.size(), 1);
	CHECK_EQ(Now().CollisionLayers[0].Name, "Enemy");
	CHECK(Now().CollisionLayers[0].Ignores.empty());
}

TEST_CASE_FIXTURE(SettingsWindow, "How loud the game is, and nothing while it is played")
{
	Turn("Audio");
	WriteRow("MostSounds", "32");
	CHECK_EQ(Now().Audio.MostSounds, 32);
	Run("Play.Start");
	Rest();
	CHECK_FALSE(Item(In("MostSounds")).IsEnabled);
	CHECK_FALSE(Item(In("Save Settings")).IsEnabled);
	Run("Play.Stop");
	Rest();
	CHECK(Item(In("MostSounds")).IsEnabled);
}

TEST_CASE("Plugins are used, set up and done without")
{
	const Tests::TemporaryFolder user;
	SettingsWindow window({.Places = {PathFromUtf8(TEST_PLUGINS)}, .User = user / "User"});
	window.Turn("Plugins");
	const std::string use = SettingsWindow::In("##use example.buoys");
	window.Click(use);
	window.Rest();
	REQUIRE_EQ(window.Now().Plugins.size(), 1);
	CHECK(window.Editor->Plugins().Find("example.buoys"));
	window.Click(SettingsWindow::In("##example.buoys settings"));
	window.Rest();
	const size_t steps = window.Editor->GetHistory().Steps().size();
	window.WriteRow("WaveSeconds", "2.5");
	CHECK_EQ(window.Editor->GetHistory().Steps().size(), steps + 1);
	CHECK_EQ(window.Now().Plugins[0].Settings.Find("WaveSeconds")->AsReal(), 2.5);
	window.Click(use);
	window.Rest();
	CHECK(window.Now().Plugins.empty());
	CHECK_FALSE(window.Editor->Plugins().Find("example.buoys"));
}

TEST_SUITE_END();
