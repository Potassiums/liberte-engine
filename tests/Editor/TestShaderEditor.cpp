// The pages of the window and the Shader Editor, as somebody uses them with a mouse and a keyboard. Nothing is drawn:
// that is in tests/Render.
#include "Editor/CountedAssets.h"
#include "Editor/ShaderGraph/NodeShape.h"
#include "Editor/Window/Modelling/Modeller.h"
#include "Editor/WindowFixture.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Assets/Material.h"
#include "Engine/Render/Components.h"
#include "Engine/ShaderGraph/ShaderNodes.h"

#include <doctest/doctest.h>
#include <imgui_internal.h>

#include <algorithm>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct PageFixture : WindowFixture
{
	explicit PageFixture(ImVec2 size = {1600, 1200})
		: WindowFixture(false, size)
	{
		MakeProject();
	}
	bool IsShown(Ui::PanelId panel) const { return Ui::IsSeen(panel); }
	// What is said about the last thing that was done.
	std::string LastStep() const
	{
		const History& history = Editor->GetHistory();
		return history.CanUndo() ? history.Steps()[history.Position() - 1].Label : "";
	}
};

// A box with a material that has these nodes: noise (2) and a value (3), joined to nothing.
struct NodesFixture : PageFixture
{
	AssetId Shader, Paint;
	std::string Box;

	NodesFixture()
	{
		Shader = Asset("Shader.Create", R"({"Path": "Rust.shader"})");
		Do("Shader.Add", R"("Nodes": [{"Id": 2, "Kind": "NoiseTexture", "Position": [-560, -40]},
			{"Id": 3, "Kind": "Value", "Position": [-560, 260]}])");
		Paint =
			Asset("Asset.Create", R"({"Path": "Paint.material", "Values": {"Shader": ")" + Shader.ToText() + "\"}}");
		Box = Put("Box", {Paint});
		Select(Box);
		Click("Shader Editor");
		Rest();
	}
	AssetId Asset(const char* command, const std::string& arguments)
	{
		return *AssetId::Parse(Run(command, arguments).Find("Asset")->AsString());
	}
	Json Do(const char* command, const std::string& arguments)
	{
		return Run(command, "{\"Shader\": \"" + Shader.ToText() + "\", " + arguments + "}");
	}
	std::string Put(const char* name, const std::vector<AssetId>& materials)
	{
		Json list = Json::MakeArray();
		for (const AssetId id : materials)
			list.Append(id.ToText());
		return Run("Entity.Create",
			WriteJson(Json::MakeObject({{"Name", name},
				{"Components",
					Json::MakeObject({{"MeshRenderer", Json::MakeObject({{"Mesh", BuiltInMesh("Cube").ToText()},
														   {"Materials", std::move(list)}})}})}})))
			.Find("Entity")
			->AsString();
	}
	void Select(const std::string& entity)
	{
		Run("Selection.Set", R"({"Entities": [")" + entity + "\"]}");
		Rest();
	}
	ShaderGraph Graph() { return **Editor->Assets().Load<ShaderGraph>(Shader); }
	ShaderNode Node(uint32_t id)
	{
		const ShaderGraph graph = Graph();
		REQUIRE(graph.Find(id));
		return *graph.Find(id);
	}
	vec3 InputOf(uint32_t id, const char* input)
	{
		const ShaderNode node = Node(id);
		return Engine::InputOf(node, *InfoOf(node.Kind).FindInput(input));
	}
	bool IsJoined(uint32_t from, const char* output, uint32_t to, const char* input)
	{
		const ShaderGraph graph = Graph();
		const ShaderWire* wire = graph.WireInto(to, input);
		return wire && *wire == ShaderWire{from, output, to, input};
	}
	void Undo()
	{
		REQUIRE(Editor->Undo().IsOk());
		Rest();
	}
	ImVec2 Empty() const // A place on the canvas without anything: above all nodes.
	{
		const ImRect canvas = Item("canvas").Place;
		return {canvas.GetCenter().x, canvas.Min.y + 26};
	}
	void OnCanvas() { ClickAt(Empty()); } // So that it is in use, with nothing picked.
	void AddValue()
	{
		OnCanvas();
		Press(ImGuiMod_Shift | ImGuiKey_A);
		Rest();
		Type("value");
		Press(ImGuiKey_Enter);
		Rest();
	}
};

} // namespace

TEST_SUITE_BEGIN("ShaderEditor");

TEST_CASE_FIXTURE(PageFixture, "The buttons at the bottom turn what lies below the viewport")
{
	using enum Ui::PanelId;
	CHECK(IsShown(Browser));
	CHECK_FALSE(IsShown(ShaderEditor));
	ClickTab("Output Log");
	Rest();
	REQUIRE(IsShown(Log));

	Click("Shader Editor");
	Rest();
	CHECK(IsShown(ShaderEditor));
	CHECK(IsShown(Viewport));
	CHECK(IsShown(Details));
	CHECK_FALSE(IsShown(Browser));
	CHECK_FALSE(IsShown(Log));
	CHECK(Editor->UserPreferences().Page == WindowPage::Shader);

	// Back again, with that in front which was.
	Click("General");
	Rest();
	CHECK(IsShown(Log));
	CHECK_FALSE(IsShown(Browser));
	CHECK_FALSE(IsShown(ShaderEditor));

	// What asks for a panel of the other page gets it.
	Shared().Show(ShaderEditor);
	Rest();
	CHECK(IsShown(ShaderEditor));
	Shared().Show(Browser);
	Rest();
	CHECK(IsShown(Browser));
	CHECK(Editor->UserPreferences().Page == WindowPage::General);
}

TEST_CASE_FIXTURE(PageFixture, "A page all of whose panels were closed gives way")
{
	using enum Ui::PanelId;
	Click("Shader Editor");
	Rest();
	Shared().IsOpen[static_cast<size_t>(ShaderEditor)] = false;
	Rest();
	CHECK(Editor->UserPreferences().Page == WindowPage::General);
	CHECK(IsShown(Browser));
	Click("Shader Editor");
	Rest();
	CHECK(IsShown(ShaderEditor));
}

TEST_CASE_FIXTURE(PageFixture, "All pages are as high as the user made one of them")
{
	const auto heightOf = [&](const char* page)
	{
		Click(page);
		Rest();
		return Item("Viewport/picture").Place.GetHeight();
	};
	const float before = heightOf("General");
	CHECK(heightOf("Shader Editor") == before);
	CHECK(heightOf("Animation") == before);
	HalveBelowViewport();
	const float after = heightOf("Animation");
	CHECK(after < before - 50);
	CHECK(heightOf("General") == after);
	CHECK(heightOf("Shader Editor") == after);
}

TEST_CASE_FIXTURE(PageFixture, "A layout from when each page had its own height gets one for all")
{
	using enum Ui::PanelId;
	const char* const others[] = {"Shader Editor", "Timeline", "Animation Graph", "State Machine"};
	const float before = Item("Viewport/picture").Place.GetHeight();
	const ImGuiWindow* view = ImGui::FindWindowByName(Ui::PanelName("Viewport").c_str());
	REQUIRE(view);
	ImGuiID below = 0;
	ImGui::DockBuilderSplitNode(view->DockId, ImGuiDir_Down, 0.5f, &below, nullptr);
	for (const char* panel : others)
		ImGui::DockBuilderDockWindow(Ui::PanelName(panel).c_str(), below);
	Rest();
	Click("Animation");
	Rest();
	REQUIRE(Item("Viewport/picture").Place.GetHeight() != before);
	Click("General");
	Rest();
	Window->KeepLayout();
	Window = std::make_unique<Ui::Shell>(*Editor);
	Shared().Frame.HasCard = false;
	Interface.MakeCurrent();
	ImGui::ClearIniSettings();
	Rest();
	const float now = Item("Viewport/picture").Place.GetHeight();
	for (const char* page : {"Shader Editor", "Animation", "General"})
	{
		Click(page);
		Rest();
		CHECK(Item("Viewport/picture").Place.GetHeight() == now);
	}
	CHECK(IsShown(Browser));
	CHECK_FALSE(IsShown(Timeline));
}

TEST_CASE_FIXTURE(PageFixture, "A layout from before there were pages gets a place for the nodes")
{
	using enum Ui::PanelId;
	// The same panels without this one.
	Window->KeepLayout();
	std::string layout = Editor->UserPreferences().Layout;
	const size_t from = layout.find("[Window][Shader Editor]");
	REQUIRE_MESSAGE(from != std::string::npos, layout);
	layout.erase(from, layout.find("\n\n", from) + 2 - from);
	Editor->UserPreferences().Layout = layout;
	Window = std::make_unique<Ui::Shell>(*Editor);
	Shared().Frame.HasCard = false;
	Interface.MakeCurrent();
	ImGui::ClearIniSettings();
	Rest();
	Click("Shader Editor");
	Rest();
	CHECK(IsShown(ShaderEditor));
	CHECK(IsShown(Viewport));
	CHECK_FALSE(IsShown(Browser));
}

TEST_CASE_FIXTURE(NodesFixture, "Wires are pulled from one socket to another, and taken off again")
{
	Drag(PlaceOf("out Noise Texture.Factor"), PlaceOf("in Material Output.Roughness"));
	CHECK(IsJoined(2, "Factor", 1, "Roughness"));
	const std::string label = LastStep();
	CHECK_MESSAGE(label.find("Connect") == 0, label);

	// From the input it comes off, and hangs on the output; let go in the open it is gone.
	Drag(PlaceOf("in Material Output.Roughness"), PlaceOf("in Material Output.Metallic"));
	CHECK(IsJoined(2, "Factor", 1, "Metallic"));
	CHECK_FALSE(IsJoined(2, "Factor", 1, "Roughness"));
	Undo(); // One step, not two.
	CHECK(IsJoined(2, "Factor", 1, "Roughness"));
	Drag(PlaceOf("in Material Output.Roughness"), Empty());
	CHECK(Graph().Wires.empty());
	Undo();
	CHECK(IsJoined(2, "Factor", 1, "Roughness"));

	// On a node: to the first input of the same sort that is free.
	Drag(PlaceOf("out Noise Texture.Color"), PlaceOf("node Material Output"));
	CHECK(IsJoined(2, "Color", 1, "BaseColor"));
	// Backwards too, from an input to an output.
	Drag(PlaceOf("in Noise Texture.Scale"), PlaceOf("out Value.Value"));
	CHECK(IsJoined(3, "Value", 2, "Scale"));
}

TEST_CASE_FIXTURE(NodesFixture, "A wire let go in the open asks for the node it goes into")
{
	Drag(PlaceOf("out Noise Texture.Factor"), Empty());
	Rest();
	REQUIRE_MESSAGE(Has("##find node"), Book.ListOf());
	Type("ramp");
	Press(ImGuiKey_Enter);
	Rest();
	const ShaderGraph graph = Graph();
	REQUIRE(graph.Nodes.size() == 4);
	const ShaderNode& ramp = graph.Nodes.back();
	CHECK(ramp.Kind == ShaderNodeKind::ColorRamp);
	CHECK(IsJoined(2, "Factor", ramp.Id, "Factor"));
	Undo(); // The node and its wire are one step.
	CHECK(Graph().Nodes.size() == 3);
	CHECK(Graph().Wires.empty());
}

TEST_CASE_FIXTURE(NodesFixture, "Nodes are added from the keyboard and from the menu")
{
	OnCanvas();
	Press(ImGuiMod_Shift | ImGuiKey_A);
	Rest();
	Type("checker");
	Press(ImGuiKey_Enter);
	Rest();
	REQUIRE(Graph().Nodes.size() == 4);
	CHECK(Graph().Nodes.back().Kind == ShaderNodeKind::CheckerTexture);
	CHECK(LastStep() == "Add Checker Texture");
	// All of it can be seen.
	const ImRect canvas = Item("canvas").Place, node = Item("node Checker Texture").Place;
	CHECK(canvas.Contains(node));

	Click("Add");
	Rest();
	Click("Maths");
	Rest();
	Click("Clamp");
	Rest();
	CHECK(Graph().Nodes.back().Kind == ShaderNodeKind::Clamp);
	CHECK(Graph().Nodes.size() == 5);
}

TEST_CASE_FIXTURE(NodesFixture, "Nodes are moved, and Esc puts them back")
{
	const vec2 before = Node(2).Position;
	const ImVec2 from = PlaceOf("node Noise Texture");
	Drag(from, {from.x + 60, from.y + 30});
	const vec2 after = Node(2).Position;
	CHECK(after.x > before.x);
	CHECK(after.y > before.y);
	CHECK(LastStep() == "Move node");
	Undo();
	CHECK(Node(2).Position == before);

	MoveTo(from);
	Button(true);
	MoveTo({from.x + 40, from.y + 40});
	MoveTo({from.x + 80, from.y + 40});
	Press(ImGuiKey_Escape);
	Button(false);
	Rest();
	CHECK(Node(2).Position == before);
	CHECK(LastStep() != "Move node");

	// On the grid, if it is wanted, and all that are picked by as much.
	Shared().Settings().Canvas.Snap = true;
	OnCanvas();
	Press(ImGuiKey_A);
	const vec2 other = Node(3).Position;
	Drag(from, {from.x + 47, from.y + 33});
	const vec2 now = Node(2).Position;
	CHECK(std::fmod(now.x, 20.0f) == 0);
	CHECK(std::fmod(now.y, 20.0f) == 0);
	CHECK(now != before);
	CHECK(Node(3).Position - other == now - before);
	CHECK(LastStep() == "Move nodes");
}

TEST_CASE_FIXTURE(NodesFixture, "A node put onto a wire goes in between")
{
	Do("Shader.Connect", R"("Wires": [[2, "Factor", 1, "Roughness"]])");
	Do("Shader.Add", R"("Nodes": [{"Id": 9, "Kind": "Math", "Position": [-300, 400]}])");
	Rest();
	OnCanvas();
	Press(ImGuiKey_Home);
	Rest();
	const ImVec2 start = PlaceOf("out Noise Texture.Factor"), end = PlaceOf("in Material Output.Roughness"),
				 title = PlaceOf("node Maths");
	Drag(title, {(start.x + end.x) / 2, (start.y + end.y) / 2 - 30});
	CHECK(IsJoined(2, "Factor", 9, "A"));
	CHECK(IsJoined(9, "Value", 1, "Roughness"));
	Undo();
	CHECK(IsJoined(2, "Factor", 1, "Roughness"));
	CHECK(Node(9).Position == vec2(-300, 400));
}

TEST_CASE_FIXTURE(NodesFixture, "Nodes are doubled, copied, muted, folded and deleted by keys")
{
	Click("node Value");
	Press(ImGuiMod_Shift | ImGuiKey_D);
	const ImVec2 at = PlaceOf("node Value");
	MoveTo({at.x + 40, at.y + 60});
	CHECK(Graph().Nodes.size() == 3); // It hangs on the pointer until it is put down.
	Press(ImGuiKey_Escape);
	Rest();
	CHECK(Graph().Nodes.size() == 4); // Where it came from, as in Blender.
	CHECK(LastStep() == "Duplicate node");
	Undo();
	CHECK(Graph().Nodes.size() == 3);

	Click("node Noise Texture");
	Press(ImGuiMod_Ctrl | ImGuiKey_C);
	Press(ImGuiMod_Ctrl | ImGuiKey_V);
	Rest();
	REQUIRE_MESSAGE(Graph().Nodes.size() == 4, Shared().LastRemark.Text);
	CHECK(Graph().Nodes.back().Kind == ShaderNodeKind::NoiseTexture);
	Press(ImGuiKey_M);
	CHECK(Graph().Nodes.back().IsMuted);
	Press(ImGuiKey_H);
	CHECK(Graph().Nodes.back().IsFolded);
	Press(ImGuiKey_Delete);
	CHECK(Graph().Nodes.size() == 3);

	// The Output stays whatever is deleted.
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Press(ImGuiKey_X);
	REQUIRE(Graph().Nodes.size() == 1);
	CHECK(Graph().Nodes[0].Kind == ShaderNodeKind::Output);
	Undo();
	CHECK(Graph().Nodes.size() == 3);
}

TEST_CASE_FIXTURE(NodesFixture, "Deleting a node can join its wires")
{
	Do("Shader.Add", R"("Nodes": [{"Id": 9, "Kind": "Clamp", "Position": [-300, 100]}],
		"Wires": [[2, "Factor", 9, "Value"], [9, "Value", 1, "Roughness"]])");
	Rest();
	Click("node Clamp");
	Press(ImGuiMod_Ctrl | ImGuiKey_X);
	CHECK(IsJoined(2, "Factor", 1, "Roughness"));
	Undo();
	CHECK(IsJoined(9, "Value", 1, "Roughness"));
}

TEST_CASE_FIXTURE(NodesFixture, "Numbers are typed and pulled in the nodes")
{
	DoubleClick("##Noise Texture.Scale");
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("12.5");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK(InputOf(2, "Scale").x == 12.5f);
	CHECK(LastStep() == "Change Noise Texture: Scale");

	const ImVec2 at = PlaceOf("##Noise Texture.Detail");
	Drag(at, {at.x + 40, at.y});
	CHECK(InputOf(2, "Detail").x > 2);
	Undo(); // All of the pull at once.
	CHECK(InputOf(2, "Detail").x == 2);
	CHECK(InputOf(2, "Scale").x == 12.5f);
	Undo();
	CHECK(InputOf(2, "Scale").x == 5);
}

TEST_CASE_FIXTURE(NodesFixture, "Choices, switches, groups, colours of a ramp and code are set in the nodes")
{
	Do("Shader.Add", R"("Nodes": [{"Id": 5, "Kind": "Math", "Position": [-320, -200]},
		{"Id": 6, "Kind": "ColorRamp", "Position": [-320, 60]},
		{"Id": 7, "Kind": "Expression", "Position": [20, 240]}])");
	Rest();
	OnCanvas();
	Press(ImGuiKey_Home);
	Rest();
	Click("Maths.Operation");
	Rest();
	Click("Subtract");
	Rest();
	CHECK(ChosenOf(Node(5), 0) == "Subtract");
	Click("##Maths.Clamp");
	Rest();
	CHECK(IsSwitchedOn(Node(5), 0));

	CHECK_FALSE(Has("in Material Output.EmissionColor"));
	Click("Material Output.Emission");
	Rest();
	CHECK(Has("in Material Output.EmissionColor"));

	Click("##add stop");
	Rest();
	CHECK(Node(6).Stops.size() == 3);
	Click("##remove stop");
	Rest();
	CHECK(Node(6).Stops.size() == 2);

	Click("Expression.Code");
	Rest();
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("a * 2 + b");
	Click("Done");
	Rest();
	CHECK(Node(7).Code == "a * 2 + b");
	CHECK(LastStep() == "Change code");
}

TEST_CASE_FIXTURE(NodesFixture, "A node gets a name of its own")
{
	Click("node Value");
	Press(ImGuiKey_F2);
	Rest();
	Type("Wetness");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK(Node(3).Label == "Wetness");
	CHECK(Has("node Wetness"));
	CHECK(Has("parameter Wetness")); // Beside the canvas it goes by it too.
	DoubleClick("##parameter Wetness");
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("0.75");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK(InputOf(3, "Value").x == 0.75f);
}

TEST_CASE_FIXTURE(NodesFixture, "Wires are cut with Ctrl and the right button")
{
	Do("Shader.Connect", R"("Wires": [[2, "Factor", 1, "Roughness"], [2, "Factor", 1, "Metallic"]])");
	Rest();
	const ImVec2 start = PlaceOf("out Noise Texture.Factor"), end = PlaceOf("in Material Output.Roughness");
	const float x = (start.x + end.x) / 2;
	Interface.MakeCurrent();
	ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, true);
	MoveTo({x, std::min(start.y, end.y) - 60});
	Button(true, 1);
	MoveTo({x, (start.y + end.y) / 2});
	MoveTo({x, std::max(start.y, end.y) + 60});
	Button(false, 1);
	ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, false);
	Rest();
	CHECK(Graph().Wires.empty());
	CHECK(LastStep() == "Cut wires");
	Undo();
	CHECK(Graph().Wires.size() == 2);
}

TEST_CASE_FIXTURE(NodesFixture, "The canvas is moved and zoomed without changing anything")
{
	const std::string last = LastStep();
	const ImVec2 before = PlaceOf("node Noise Texture");
	MoveTo(Empty());
	Button(true, 2);
	MoveTo({Empty().x + 30, Empty().y - 20});
	Button(false, 2);
	const ImVec2 after = PlaceOf("node Noise Texture");
	CHECK(after.x == doctest::Approx(before.x + 30).epsilon(0.01));
	CHECK(after.y == doctest::Approx(before.y - 20).epsilon(0.01));

	const float width = Item("node Noise Texture").Place.GetWidth();
	MoveTo(after);
	ImGui::GetIO().AddMouseWheelEvent(0, 1);
	Step();
	Step();
	CHECK(Item("node Noise Texture").Place.GetWidth() > width);
	ImGui::GetIO().AddMouseWheelEvent(0, -1);
	Step();
	Step();
	CHECK(Item("node Noise Texture").Place.GetWidth() == doctest::Approx(width).epsilon(0.02));
	CHECK(LastStep() == last);
}

TEST_CASE_FIXTURE(PageFixture, "The page is ready for nodes before anything was selected")
{
	Click("Shader Editor");
	Rest();
	CHECK(Has("node Material Output"));
	const size_t steps = Editor->GetHistory().Position();
	const ImRect canvas = Item("canvas").Place;
	ClickAt({canvas.Min.x + 60, canvas.Min.y + 40}, 1); // Off the node.
	Rest();
	Type("checker");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK(Has("node Checker Texture"));
	const auto made = [&](const char* kind)
	{ return Run("Asset.List", std::format(R"({{"Kind": "{}"}})", kind)).Find("Assets")->AsArray().size(); };
	const size_t materials = made("Material"), shaders = made("Shader");
	CHECK(Editor->Assets().FindFile("Materials/New Material.material"));
	CHECK(Editor->Assets().FindFile("Materials/New Material.shader"));
	CHECK(Editor->GetHistory().Position() == steps + 1);
	CHECK(LastStep() == "Add Checker Texture");

	// What is done next goes to the same two files. They stay when it is all undone, as every file does, but the page
	// is empty again.
	Click("node Checker Texture");
	Press(ImGuiKey_Delete);
	Rest();
	CHECK_FALSE(Has("node Checker Texture"));
	CHECK(made("Material") == materials);
	CHECK(made("Shader") == shaders);
	REQUIRE(Editor->Undo().IsOk());
	REQUIRE(Editor->Undo().IsOk());
	Rest();
	CHECK(made("Material") == materials);
	CHECK(made("Shader") == shaders);
	CHECK(Has("node Material Output"));
	CHECK_FALSE(Has("node Checker Texture"));
}

TEST_CASE_FIXTURE(NodesFixture, "Nodes of a material without a shader become files with the first change")
{
	const AssetId plain =
		Asset("Asset.Create", R"({"Path": "Things/Red.material", "Values": {"Color": [1, 0, 0, 1]}})");
	Select(Put("Red box", {plain}));
	const size_t steps = Editor->GetHistory().Position();
	const auto shader = [&] { return (*Editor->Assets().Load<Material>(plain))->Shader; };

	// Only moved: nothing was made of it, and it stays there.
	const ImVec2 from = PlaceOf("node Material Output");
	Drag(from, {from.x + 60, from.y + 30});
	Rest();
	CHECK(PlaceOf("node Material Output").x == doctest::Approx(from.x + 60).epsilon(0.01));
	CHECK_FALSE(shader());
	CHECK(Editor->GetHistory().Position() == steps);

	// A number that is dragged is one step, the files and all.
	const ImVec2 at = PlaceOf("##Material Output.Roughness");
	Drag(at, {at.x + 40, at.y});
	Rest();
	REQUIRE(shader());
	CHECK(Editor->GetHistory().Position() == steps + 1);
	CHECK(PlaceOf("node Material Output").x == doctest::Approx(from.x + 60).epsilon(0.01));
	Shader = shader();
	CHECK(InputOf(1, "Roughness").x > 0.5f);
	CHECK(InputOf(1, "BaseColor") == vec3(1, 0, 0));
	Undo();
	CHECK_FALSE(shader());
	CHECK(Has("node Material Output"));
}

TEST_CASE_FIXTURE(NodesFixture, "A colour that Esc leaves in the middle of a drag is that of the material")
{
	const AssetId plain =
		Asset("Asset.Create", R"({"Path": "Things/Red.material", "Values": {"Color": [1, 0, 0, 1]}})");
	Select(Put("Red box", {plain}));
	const size_t steps = Editor->GetHistory().Position();
	const auto shader = [&] { return (*Editor->Assets().Load<Material>(plain))->Shader; };
	for (const bool isFirst : {true, false}) // The first time there are no files yet.
	{
		Click("##Material Output.BaseColor");
		Rest();
		const ImVec2 at = PlaceOf("hsv");
		MoveTo(at);
		Button(true);
		MoveTo({at.x + 10, at.y + 10});
		MoveTo({at.x + (isFirst ? 20 : -20), at.y + 10});
		Press(ImGuiKey_Escape); // It closes the colours, and nobody says any more that the drag is over.
		Rest();
		CHECK_FALSE(Has("hsv"));
		Button(false);
		Rest();
		REQUIRE(shader());
		Shader = shader();
		CHECK(InputOf(1, "BaseColor") != vec3(1, 0, 0));
		CHECK(Editor->GetHistory().Position() == steps + (isFirst ? 1 : 2)); // The next one is a step of its own.
	}
	Undo();
	Undo();
	CHECK_FALSE(shader());
	CHECK(Editor->GetHistory().Position() == steps);
}

TEST_CASE_FIXTURE(NodesFixture, "A first drag that is taken back leaves the material as it was")
{
	const AssetId plain = Asset("Asset.Create", R"({"Path": "Things/Red.material"})");
	Select(Put("Red box", {plain}));
	const size_t steps = Editor->GetHistory().Position();
	const auto shader = [&] { return (*Editor->Assets().Load<Material>(plain))->Shader; };
	const ImVec2 node = PlaceOf("node Material Output");
	Drag(node, {node.x + 60, node.y + 30});
	Rest();
	const ImVec2 at = PlaceOf("##Material Output.Roughness");
	for (const bool withEsc : {true, false}) // Or by hand.
	{
		MoveTo(at);
		Button(true);
		MoveTo({at.x + 20, at.y});
		MoveTo({at.x + 40, at.y});
		Rest();
		if (withEsc)
			Press(ImGuiKey_Escape);
		else
			MoveTo(at);
		Button(false);
		Rest();
		CHECK_FALSE(shader());
		CHECK(Editor->GetHistory().Position() == steps);
		CHECK_FALSE(Editor->GetHistory().CanRedo());
		CHECK_FALSE(std::filesystem::exists(Folder / "Courtyard/Things/Red.shader"));
		CHECK(PlaceOf("node Material Output").x == doctest::Approx(node.x + 60).epsilon(0.01)); // Where it was put.
	}
	Drag(at, {at.x + 40, at.y}); // And it can be changed as before.
	Rest();
	CHECK(shader());
	CHECK(Editor->GetHistory().Position() == steps + 1);
	CHECK(std::filesystem::exists(Folder / "Courtyard/Things/Red.shader"));
}

TEST_CASE_FIXTURE(NodesFixture, "Nodes that belong to nothing any more are not changed, and it is said once")
{
	const std::string box = Put("White box", {}); // It has the material that the engine brings.
	Select(box);
	REQUIRE(Has("node Material Output"));
	Run("Entity.Delete", R"({"Entities": [")" + box + R"("]})");
	Rest();
	REQUIRE(Has("node Material Output"));
	const size_t steps = Editor->GetHistory().Position();
	const uint64_t said = Log::LastNumber();
	const ImVec2 at = PlaceOf("##Material Output.Roughness");
	MoveTo(at);
	Button(true);
	for (int i = 1; i < 12; i++)
		MoveTo({at.x + float(i) * 5, at.y});
	Button(false);
	Rest();
	CHECK(Shared().LastRemark.Text.find("cannot be changed") != std::string::npos);
	CHECK(Log::LastNumber() == said + 1);
	CHECK(Editor->GetHistory().Position() == steps);
	CHECK_FALSE(std::filesystem::exists(Folder / "Courtyard/Materials"));
	AddValue();
	CHECK(Editor->GetHistory().Position() == steps);
}

TEST_CASE_FIXTURE(NodesFixture, "A material that is gone takes the name of what had it along")
{
	const AssetId plain = Asset("Asset.Create", R"({"Path": "Things/Red.material"})");
	Select(Put("Crate", {plain}));
	CHECK(Has("path Crate"));
	Run("Selection.Set", R"({"Entities": []})");
	Rest();
	Run("File.Delete", R"({"Paths": ["Things/Red.material"]})");
	Rest();
	CHECK_FALSE(Has("path Crate"));
	CHECK(Has("node Material Output"));
}

TEST_CASE_FIXTURE(NodesFixture, "A material has nodes that look as it does")
{
	const AssetId plain = Asset(
		"Asset.Create", R"({"Path": "Things/Red.material", "Values": {"Color": [1, 0, 0, 1], "Roughness": 0.25}})");
	const std::string entity = Put("Red box", {plain});
	Select(entity);
	CHECK(Has("node Material Output"));
	CHECK_FALSE((*Editor->Assets().Load<Material>(plain))->Shader);
	AddValue();
	const std::shared_ptr<const Material> material = *Editor->Assets().Load<Material>(plain);
	REQUIRE(material->Shader);
	CHECK(Editor->Assets().Find(material->Shader)->Path == "Things/Red.shader"); // Beside it.
	CHECK(Has("node Material Output"));
	Shader = material->Shader;
	CHECK(InputOf(1, "BaseColor") == vec3(1, 0, 0));
	CHECK(InputOf(1, "Roughness").x == 0.25f);
	Undo();
	CHECK_FALSE((*Editor->Assets().Load<Material>(plain))->Shader);
	CHECK(Has("node Material Output"));
	CHECK_FALSE(Has("node Value"));
}

TEST_CASE_FIXTURE(NodesFixture, "What is shown follows the selection unless it is pinned")
{
	const AssetId plain = Asset("Asset.Create", R"({"Path": "Plain.material"})");
	const std::string other = Put("Other", {plain});
	Select(other);
	CHECK(Has("node Material Output"));
	CHECK_FALSE(Has("node Noise Texture"));
	Select(Box);
	CHECK(Has("node Noise Texture"));
	Click("##pin shader");
	Select(other);
	CHECK(Has("node Noise Texture"));
	Click("##pin shader");
	Rest();
	CHECK_FALSE(Has("node Noise Texture"));

	// Nothing: what was shown stays.
	Select(Box);
	Run("Selection.Set", R"({"Entities": []})");
	Rest();
	CHECK(Has("node Noise Texture"));
}

TEST_CASE_FIXTURE(
	NodesFixture, "Each material of a mesh can be shown, and one out of a model's file gets nodes of its own")
{
	const std::string source = PathToUtf8(PathFromUtf8(TESTS_FOLDER) / "Assets/Mannequin/Mannequin.glb");
	Run("Asset.Import", WriteJson(Json::MakeObject({{"Files", Json::MakeArray({source})}})));
	const AssetId mesh = *AssetId::Parse(Run("Asset.List", R"({"Kind": "Mesh", "Name": "Mannequin"})")
			.Find("Assets")
			->AsArray()[0]
			.Find("Asset")
			->AsString());
	const std::string entity = Run(
		"Entity.Create", R"({"Name": "Figure", "Components": {"MeshRenderer": {"Mesh": ")" + mesh.ToText() + "\"}}}")
								   .Find("Entity")
								   ->AsString();
	Select(entity);
	CHECK(Has("node Material Output"));
	Click("slot");
	Rest();
	Click("slot 2");
	Rest();
	AddValue();
	CHECK(Has("node Material Output"));
	// The file stays as it was; the entity has a copy of the material, in the second place.
	const World& world = Editor->Shown();
	const std::vector<AssetId> own = world.TryGet<MeshRenderer>(world.Find(*EntityId::Parse(entity)))->Materials;
	REQUIRE(own.size() == 2);
	CHECK_FALSE(own[0]);
	CHECK((*Editor->Assets().Load<Material>(own[1]))->Shader);
	Undo();
	CHECK(world.TryGet<MeshRenderer>(world.Find(*EntityId::Parse(entity)))->Materials.empty());
}

TEST_CASE_FIXTURE(NodesFixture, "An error stands at the canvas and leads to its node")
{
	Do("Shader.Add", R"("Nodes": [{"Id": 8, "Kind": "Expression", "Code": "a +", "Position": [-300, 40]}],
		"Wires": [[8, "Vector", 1, "BaseColor"]])");
	Rest();
	Editor->Shaders().Finish();
	Rest();
	REQUIRE(Has("shader error"));
	const ImVec2 before = PlaceOf("node Noise Texture");
	Click("shader error");
	Rest();
	CHECK(Has("node Expression"));
	CHECK((!Has("node Noise Texture") || PlaceOf("node Noise Texture").x != before.x)); // The canvas went there.
	Do("Shader.Set", R"("Nodes": [{"Id": 8, "Code": "a + b"}])");
	Editor->Shaders().Finish();
	Rest();
	CHECK_FALSE(Has("shader error"));
}

TEST_CASE_FIXTURE(NodesFixture, "The page works at every height")
{
	ImGuiWindow* window = ImGui::FindWindowByName(Ui::PanelName("Shader Editor").c_str());
	REQUIRE(window);
	ImGui::DockContextQueueUndockWindow(ImGui::GetCurrentContext(), window);
	Rest();
	const float before = window->Size.y;
	for (float high = 460; high > 60; high -= 12)
	{
		ImGui::SetWindowSize(window, {1100, high}); // The fixture sees to it that nothing is wrong with it.
		Step();
		Step();
	}
	CHECK(window->Size.y < before);
}

TEST_CASE_FIXTURE(NodesFixture, "The code that is made of the nodes can be read beside them")
{
	Click("##shader code");
	Rest();
	CHECK(Has("##copy code"));
	Click("##copy code");
	CHECK(Clipboard.find("void FillSurface(") != std::string::npos);
}

TEST_CASE_FIXTURE(NodesFixture, "Nothing is changed while a game is played")
{
	Run("Play.Start");
	Rest();
	const ShaderGraph before = Graph();
	Shared().Show(Ui::PanelId::ShaderEditor);
	Rest();
	OnCanvas();
	Press(ImGuiKey_A);
	Press(ImGuiKey_Delete);
	const ImVec2 from = PlaceOf("node Noise Texture");
	Drag(from, {from.x + 60, from.y + 30});
	Rest();
	CHECK(Graph() == before);
	CHECK(PlaceOf("node Noise Texture").x == doctest::Approx(from.x)); // Nor does it look as if.
	Run("Play.Stop");
}

TEST_CASE_FIXTURE(NodesFixture, "A double click on a shader in the Content Browser opens it")
{
	Click("General");
	Rest();
	Run("Selection.Set", R"({"Entities": []})");
	Rest();
	DoubleClick("Rust");
	Rest();
	CHECK(IsShown(Ui::PanelId::ShaderEditor));
	CHECK(Has("node Noise Texture"));
}

TEST_CASE_FIXTURE(NodesFixture, "What is shown is not read again for every picture")
{
	const auto counted = Tests::CountedAssets::AddTo(Editor->Assets());
	const std::string cube = Run("Entity.Create", R"({"Name": "Counted", "Components": {"MeshRenderer": {"Mesh": ")" +
													  Tests::CountedAssets::Mesh().ToText() + "\"}}}")
								 .Find("Entity")
								 ->AsString();
	Select(cube);
	CHECK(Has("node Material Output"));
	const int before = counted->Reads;
	CHECK(before > 0);
	for (int i = 0; i < 20; i++)
		Step();
	CHECK(counted->Reads == before);
}

TEST_CASE_FIXTURE(NodesFixture, "What was made in the Modelling Mode has materials as well")
{
	const std::string box = Run("Mesh.MakeForm", R"({"Form": "Box"})").Find("Entity")->AsString();
	Select(box);
	CHECK_FALSE(Has("slot")); // One material.
	AddValue();
	const World& world = Editor->Scene();
	const std::vector<AssetId> materials = world.TryGet<MeshRenderer>(world.Find(*EntityId::Parse(box)))->Materials;
	REQUIRE(materials.size() == 1); // It had the engine's own before: that is copied for it.
	const auto material = Editor->Assets().Load<Material>(materials[0]);
	REQUIRE(material);
	CHECK((*material)->Shader);
	CHECK(Has("node Material Output"));
}

TEST_CASE_FIXTURE(NodesFixture, "A shape in the making waits while somebody works on nodes")
{
	Press(ImGuiMod_Shift | ImGuiKey_5);
	Rest();
	Click("Modelling/Box");
	Click("Viewport/picture");
	Ui::Modeller& tools = Shared().ModelTools();
	REQUIRE(tools.IsReady());

	// The keys that would accept or cancel it, or build with it, are the canvas's now.
	Click("node Value");
	Press(ImGuiKey_Enter);
	Press(ImGuiKey_E);
	Press(ImGuiKey_X);
	Rest();
	CHECK(Graph().Find(3) == nullptr);
	Press(ImGuiKey_Escape);
	Rest();
	CHECK(tools.InUse() == Ui::ToolId::Box);
	CHECK(tools.IsReady());

	// What was done last is undone first, whichever of the two it was.
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	CHECK(Graph().Find(3) != nullptr);
	CHECK(tools.IsReady());
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	CHECK_FALSE(tools.IsReady());
	CHECK(Graph().Find(3) != nullptr);
}

TEST_SUITE_END();
