// The Modelling Mode as somebody uses it with a mouse and a keyboard. What the tools make is tested by itself, in
// Forms, Modelling and MeshCommands.
#include "Editor/Modelling/MeshTools.h"
#include "Editor/Window/Modelling/Modeller.h"
#include "Editor/WindowFixture.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Render/Components.h"

#include <doctest/doctest.h>

using namespace Engine;
using namespace Engine::Editor;
using Ui::ToolId;

namespace
{

struct ModelFixture : WindowFixture
{
	ModelFixture()
		: WindowFixture(false, {1600, 1300}) // High enough for all settings of a tool.
	{
		MakeProject();
		Press(ImGuiMod_Shift | ImGuiKey_5);
		Rest();
		Editor->View().LookAt({4, 6, 8}, {0, 0, 0});
		Rest();
	}

	Ui::Modeller& Tools() { return Shared().ModelTools(); }
	const ImRect& Picture() const { return Item("Viewport/picture").Place; }
	// Where something is on the screen.
	ImVec2 At(vec3 place) const
	{
		const ImRect& picture = Picture();
		const ViewPicture seen{Editor->View().Eye({}), {picture.GetWidth(), picture.GetHeight()}};
		const std::optional<vec2> point = seen.PointOf(place);
		REQUIRE(point);
		return {picture.Min.x + point->x, picture.Min.y + point->y};
	}
	void ClickOn(vec3 place) { ClickAt(At(place)); }
	std::vector<std::string> Names() const
	{
		std::vector<std::string> names;
		for (const World::OutlineEntry& entry : Editor->Scene().Outline())
			names.push_back(Editor->Scene().NameOf(entry.At));
		return names;
	}
	Entity Named(std::string_view name) const
	{
		for (const World::OutlineEntry& entry : Editor->Scene().Outline())
			if (Editor->Scene().NameOf(entry.At) == name)
				return entry.At;
		FAIL("there is no ", std::string(name));
		return Entity::None;
	}
	Transform PlaceOfThing(std::string_view name) const { return *Editor->Scene().TryGet<Transform>(Named(name)); }
	const EditMesh& MeshOf(std::string_view name) const
	{
		return *Editor->Scene().TryGet<EditableMesh>(Named(name))->Content;
	}
	const Splines& LinesOf(std::string_view name) const { return *Editor->Scene().TryGet<Splines>(Named(name)); }
	size_t StepsDone() const { return Editor->GetHistory().Position(); }
	std::string LastStep() const { return Editor->GetHistory().Steps()[StepsDone() - 1].Label; }
	std::string Remark() { return Shared().LastRemark.Text; }
};

bool AreNear(vec3 a, vec3 b, float within = 0.03f)
{
	return glm::length(a - b) < within;
}

} // namespace

TEST_SUITE_BEGIN("ModellingMode");

TEST_CASE_FIXTURE(WindowFixture, "The mode is chosen in the toolbar or by its keys, and brings the panel of its tools")
{
	Rest();
	const ImRect before = Item("Viewport/picture").Place;
	CHECK_FALSE(Has("Modelling/Box"));
	Click("##shell/mode");
	Click("Modelling Mode");
	Rest();
	CHECK(Shared().ModeNow() == EditMode::Modelling);
	// Left of the viewport, which makes room for it.
	const ImRect box = Item("Modelling/Box").Place, small = Item("Viewport/picture").Place;
	CHECK_LT(box.Max.x, small.Min.x);
	CHECK_GT(small.Min.x, before.Min.x + 200);
	for (size_t i = 0; i < Ui::s_ToolCount; i++)
		CHECK(Has(std::string("Modelling/") + Ui::TextOf(static_cast<ToolId>(i)).Name));

	Press(ImGuiMod_Shift | ImGuiKey_1);
	Rest();
	CHECK_FALSE(Has("Modelling/Box"));
	CHECK_EQ(Item("Viewport/picture").Place.Min.x, before.Min.x);
	Press(ImGuiMod_Shift | ImGuiKey_5);
	Rest();
	CHECK(Has("Modelling/Box"));
}

TEST_CASE_FIXTURE(SessionFixture, "A layout from before there was such a panel gets it beside the viewport")
{
	const auto draw = [&](Ui::Interface& interface, Ui::Shell& shell, int times)
	{
		for (int i = 0; i < times; i++)
		{
			ImGui::GetIO().DisplaySize = {1600, 900};
			ImGui::GetIO().DeltaTime = 1.0f / 60;
			interface.Begin(1);
			shell.Draw();
			interface.End();
			interface.SkipDrawing();
		}
	};
	{
		Ui::Interface interface;
		Ui::Shell shell(*Editor);
		shell.Shared().Frame.HasCard = false;
		draw(interface, shell, 10);
		shell.KeepLayout();
	}
	// As such a file is: nothing in it has the panel's name.
	std::string& layout = Editor->UserPreferences().Layout;
	const size_t at = layout.find("[Window][" + Ui::PanelName("Modelling"));
	if (at != std::string::npos)
		layout.erase(at, layout.find("\n\n", at) + 2 - at);
	Editor->UserPreferences().Mode = EditMode::Modelling;
	Ui::Interface interface;
	const Ui::ItemBook& book = interface.NameItems();
	Ui::Shell shell(*Editor);
	shell.Shared().Frame.HasCard = false;
	draw(interface, shell, 10);
	REQUIRE(book.Find("Modelling/Box"));
	const ImRect picture = book.Find("Viewport/picture")->Place;
	CHECK_LT(book.Find("Modelling/Box")->Place.Max.x, picture.Min.x);
	CHECK_GT(picture.GetWidth(), 500);
}

TEST_CASE_FIXTURE(ModelFixture, "A box is put down where one clicks, and is in the scene when it is accepted")
{
	const size_t steps = StepsDone();
	Click("Modelling/Box");
	CHECK(Tools().InUse() == ToolId::Box);
	CHECK_FALSE(Tools().IsReady());
	// It goes along with the pointer.
	MoveTo(At({1, 0, 1}));
	Step();
	REQUIRE_EQ(Tools().Preview()->Bodies.size(), 1);
	CHECK(AreNear(vec3(Tools().Preview()->Bodies[0].Place[3]), {1, 0, 1}));
	MoveTo(At({-1, 0, 0.5f}));
	Step();
	CHECK(AreNear(vec3(Tools().Preview()->Bodies[0].Place[3]), {-1, 0, 0.5f}));

	ClickOn({1, 0, 1});
	CHECK(Tools().IsReady());
	MoveTo(At({-2, 0, 0}));
	CHECK(AreNear(vec3(Tools().Preview()->Bodies[0].Place[3]), {1, 0, 1})); // There it stays.
	CHECK(Names().empty());
	CHECK_EQ(StepsDone(), steps);

	Press(ImGuiKey_Enter);
	CHECK(Tools().InUse() == ToolId::None);
	CHECK(Names() == std::vector<std::string>{"Box"});
	CHECK(AreNear(PlaceOfThing("Box").Position, {1, 0, 1}));
	CHECK_EQ(PlaceOfThing("Box").Position.y, 0);
	CHECK_EQ(MeshOf("Box").Triangles.size(), 12);
	CHECK_EQ(StepsDone(), steps + 1);
	CHECK_EQ(LastStep(), "Make box");
	CHECK(Editor->Selected() == std::vector{Editor->Scene().IdOf(Named("Box"))});

	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK(Names().empty());
}

TEST_CASE_FIXTURE(ModelFixture, "With Shift one after the other is put down, each on what is there")
{
	Click("Modelling/Cylinder");
	Hold(ImGuiMod_Shift, true);
	ClickOn({0, 0, 0});
	CHECK(Names() == std::vector<std::string>{"Cylinder"});
	CHECK(Tools().InUse() == ToolId::Cylinder);
	CHECK_FALSE(Tools().IsReady());
	const double height = Modelling::BoxOf(MeshOf("Cylinder")).Max.y;
	ClickOn({0, float(height), 0});
	Hold(ImGuiMod_Shift, false);
	CHECK(Names() == std::vector<std::string>{"Cylinder", "Cylinder 2"});
	CHECK(AreNear(PlaceOfThing("Cylinder 2").Position, {0, height, 0}, 0.06f));
	Press(ImGuiKey_Escape);
	CHECK(Tools().InUse() == ToolId::None);
	CHECK_EQ(Names().size(), 2);
}

TEST_CASE_FIXTURE(ModelFixture, "What a tool did is undone step by step, and a cancelled one comes back")
{
	Click("Modelling/Box");
	ClickOn({0, 0, 0});
	Click("Modelling/Width");
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("3");
	Press(ImGuiKey_Enter);
	const auto width = [&] { return Modelling::BoxOf(*Tools().Preview()->Bodies[0].Mesh.Content).Size().x; };
	CHECK_EQ(width(), doctest::Approx(3));
	CHECK(Tools().IsReady()); // That Enter was the field's.

	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK_EQ(width(), doctest::Approx(1));
	Press(ImGuiMod_Ctrl | ImGuiKey_Y);
	CHECK_EQ(width(), doctest::Approx(3));
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK_FALSE(Tools().IsReady());
	CHECK(Tools().InUse() == ToolId::Box);
	Press(ImGuiMod_Ctrl | ImGuiKey_Y);
	Press(ImGuiMod_Ctrl | ImGuiKey_Y);
	CHECK(Tools().IsReady());
	CHECK_EQ(width(), doctest::Approx(3));

	Click("Viewport/Cancel");
	CHECK(Tools().InUse() == ToolId::None);
	CHECK_EQ(Remark(), "Box was cancelled. Ctrl+Z brings it back");
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	REQUIRE(Tools().InUse() == ToolId::Box);
	CHECK_EQ(width(), doctest::Approx(3));
	Click("Viewport/Accept");
	CHECK(Names() == std::vector<std::string>{"Box"});

	// The next one is as wide: measures are kept.
	Click("Modelling/Box");
	MoveTo(At({2, 0, 2}));
	Step();
	CHECK_EQ(width(), doctest::Approx(3));
}

TEST_CASE_FIXTURE(ModelFixture, "Steps of the scene and of a tool are undone in the order they were made")
{
	Click("Modelling/Box");
	ClickOn({0, 0, 0});
	Create("Other");
	Rest();
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK(Names().empty());
	CHECK(Tools().IsReady());
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK_FALSE(Tools().IsReady());
	Press(ImGuiMod_Ctrl | ImGuiKey_Y);
	CHECK(Tools().IsReady());
	CHECK(Names().empty());
	Press(ImGuiMod_Ctrl | ImGuiKey_Y);
	CHECK(Names() == std::vector<std::string>{"Other"});
}

TEST_CASE_FIXTURE(ModelFixture, "Until it is accepted the gizmo moves and turns what was made")
{
	Click("Modelling/Box");
	ClickOn({0, 0, 0});
	MoveTo(At({-3, 0, 3}));
	const float arrow = 80 / glm::length(vec2(At({1, 0, 0}).x - At({0, 0, 0}).x, At({1, 0, 0}).y - At({0, 0, 0}).y));
	Drag(At({arrow, 0, 0}), At({arrow + 1.5f, 0, 0}));
	const vec3 moved(Tools().Preview()->Bodies[0].Place[3]);
	CHECK(AreNear(moved, {1.5f, 0, 0}, 0.1f));
	CHECK_EQ(moved.y, 0);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK(AreNear(vec3(Tools().Preview()->Bodies[0].Place[3]), {0, 0, 0}));
	Press(ImGuiMod_Ctrl | ImGuiKey_Y);
	CHECK(AreNear(vec3(Tools().Preview()->Bodies[0].Place[3]), moved));
	// Esc in the middle takes back only that.
	MoveTo(At(moved + vec3(arrow, 0, 0)));
	Button(true);
	MoveTo(At(moved + vec3(arrow + 1, 0, 0)));
	MoveTo(At(moved + vec3(arrow + 2, 0, 0)));
	CHECK_FALSE(AreNear(vec3(Tools().Preview()->Bodies[0].Place[3]), moved, 0.5f));
	Press(ImGuiKey_Escape);
	Button(false);
	CHECK(AreNear(vec3(Tools().Preview()->Bodies[0].Place[3]), moved));
	CHECK(Tools().IsReady());
	Press(ImGuiKey_Enter);
	CHECK(AreNear(PlaceOfThing("Box").Position, moved));
}

TEST_CASE_FIXTURE(ModelFixture, "It stands on the surface under the pointer, square to it if that is wanted")
{
	// A slope of 30 degrees, down towards +X.
	Run("Entity.Create",
		With(R"({"Name": "Slope", "Components": {"Transform": {"Rotation": [0, 0, -30], "Scale": [6, 0.01, 6]},
			"MeshRenderer": {"Mesh": $1}}})",
			{BuiltInMesh("Cube").ToText()}));
	const vec3 up = FromEulerDegrees({0, 0, -30}) * vec3(0, 1, 0), foot = up * 0.005f;
	Click("Modelling/Cone");
	MoveTo(At(foot));
	Step();
	const auto upright = [&] { return vec3(Tools().Preview()->Bodies[0].Place[1]); };
	CHECK(AreNear(vec3(Tools().Preview()->Bodies[0].Place[3]), foot));
	CHECK(AreNear(upright(), {0, 1, 0}));
	Click("Modelling/Align to Surface");
	MoveTo(At(foot));
	Step();
	CHECK(AreNear(upright(), up));
	// What is flat lies a little above it, else the two would flicker in one another.
	Click("Modelling/Disc");
	MoveTo(At(foot));
	Step();
	const vec3 over = vec3(Tools().Preview()->Bodies[0].Place[3]) - foot;
	CHECK_EQ(glm::dot(over, up), doctest::Approx(0.01).epsilon(0.02));
	// At a height instead.
	Click("Modelling/Height");
	MoveTo(At({0.5f, 0, 1}));
	Step();
	CHECK(AreNear(vec3(Tools().Preview()->Bodies[0].Place[3]), {0.5f, 0, 1}));
	CHECK(AreNear(upright(), {0, 1, 0}));
}

TEST_CASE_FIXTURE(ModelFixture, "A tool that needs something says so, and another tool accepts what is ready")
{
	Click("Modelling/Revolve Spline");
	CHECK(Tools().InUse() == ToolId::None);
	CHECK_EQ(Tools().WhyNot(ToolId::RevolveSpline),
		"Select a line first, one that was made with Draw Spline or Extract Spline");
	CHECK_EQ(Tools().WhyNot(ToolId::ExtractSpline), "Select a mesh first, one that was made here");

	Click("Modelling/Sphere");
	ClickOn({0, 0, 0});
	Click("Modelling/Disc");
	CHECK(Names() == std::vector<std::string>{"Sphere"});
	CHECK(Tools().InUse() == ToolId::Disc);
	ClickOn({2, 0, 2});
	// So does leaving the mode, and playing.
	Press(ImGuiMod_Shift | ImGuiKey_1);
	CHECK(Names() == std::vector<std::string>{"Sphere", "Disc"});
	Press(ImGuiMod_Shift | ImGuiKey_5);
	Rest();
	Click("Modelling/Torus");
	ClickOn({-2, 0, 2});
	Click("##shell/##Play");
	Rest();
	CHECK(Shared().IsPlaying());
	CHECK_EQ(Names().size(), 3);
}

TEST_CASE_FIXTURE(ModelFixture, "What is not accepted yet is not lost without a word")
{
	Run("Scene.Save", R"({"Path": "Main.scene"})");
	Rest();
	Click("Modelling/Box");
	ClickOn({0, 0, 0});
	Press(ImGuiKey_Delete);
	CHECK_EQ(Remark(), "Accept or cancel Box first");
	Press(ImGuiMod_Ctrl | ImGuiKey_S);
	CHECK_EQ(Remark(), "Saved, but without the Box: it is not accepted yet");
	CHECK_FALSE(Editor->IsModified());
	Press(ImGuiMod_Ctrl | ImGuiKey_N);
	Rest();
	REQUIRE(ImGui::GetTopMostPopupModal());
	Click("Save");
	Rest();
	CHECK(Names().empty()); // The new scene.
	Run("Scene.Open", R"({"Path": "Main.scene"})");
	Rest();
	CHECK(Names() == std::vector<std::string>{"Box"});

	// Another scene ends the tool.
	Click("Modelling/Box");
	ClickOn({3, 0, 0});
	CHECK(Tools().IsReady());
	Run("Scene.New", R"({"DiscardChanges": true})");
	Rest();
	CHECK(Tools().InUse() == ToolId::None);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK(Tools().InUse() == ToolId::None);
}

// --- drawing ---

TEST_CASE_FIXTURE(ModelFixture, "An outline is drawn corner by corner and pulled up")
{
	Click("Modelling/Extrude Polygon");
	ClickOn({0, 0, 0});
	ClickOn({2.1f, 0, 0.1f}); // On the grid that is 2, 0.
	ClickOn({2, 0, -1});
	ClickOn({0, 0, -1});
	ClickOn({0.5f, 0, -2});
	Press(ImGuiKey_Backspace);
	CHECK_FALSE(Tools().IsReady());
	ClickOn({0, 0, 0}); // Closes it.
	MoveTo(At({0, 1.4f, 0}));
	Step();
	CHECK_EQ(Modelling::BoxOf(*Tools().Preview()->Bodies.at(0).Mesh.Content).Size().y, doctest::Approx(1.5));
	ClickAt(At({0, 1.4f, 0}));
	Press(ImGuiKey_Enter);
	REQUIRE(Names() == std::vector<std::string>{"Polygon"});
	CHECK_EQ(LastStep(), "Make polygon");
	CHECK(AreNear(PlaceOfThing("Polygon").Position, {1, 0, -0.5f}, 1e-5f)); // Its middle, on the ground.
	const dvec3 size = Modelling::BoxOf(MeshOf("Polygon")).Size();
	CHECK(AreNear(vec3(size), {2, 1.5f, 1}, 1e-5f));
	CHECK(Modelling::IsClosed(MeshOf("Polygon")));
	CHECK_GT(Modelling::VolumeOf(MeshOf("Polygon")), 2.99); // Not inside out.
}

TEST_CASE_FIXTURE(ModelFixture, "Two clicks give a rectangle or a circle, and a third its corners or its hole")
{
	Click("Modelling/Extrude Polygon");
	Click("Modelling/Shape");
	Click("Ring");
	ClickOn({0, 0, 0});
	ClickOn({2, 0, 0});
	MoveTo(At({1, 0, 0}));
	Step();
	ClickOn({1, 0, 0});
	// At once: as high as the last one, which is the standard.
	ClickOn({1, 0, 0});
	CHECK(Tools().IsReady());
	Click("Modelling/###Sides");
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("64");
	Press(ImGuiKey_Enter);
	Click("Viewport/Accept");
	CHECK(AreNear(vec3(Modelling::BoxOf(MeshOf("Polygon")).Size()), {4, 1, 4}, 1e-4f));
	CHECK_EQ(Modelling::VolumeOf(MeshOf("Polygon")), doctest::Approx(3 * 3.14159).epsilon(0.01));
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);

	// Upon a wall it grows out of that.
	Run("Entity.Create",
		With(R"({"Name": "Wall", "Components": {"Transform": {"Scale": [6, 6, 1]}, "MeshRenderer": {"Mesh": $1}}})",
			{BuiltInMesh("Cube").ToText()}));
	Click("Modelling/Extrude Polygon");
	Click("Modelling/Shape");
	Click("Rectangle");
	ClickOn({-1, -1, 0.5f});
	ClickOn({1, 1, 0.5f});
	Click("Viewport/Accept"); // In the middle of the height: as high as the last one.
	const Transform place = PlaceOfThing("Polygon");
	CHECK(AreNear(place.Position, {0, 0, 0.5f}, 1e-5f));
	CHECK(AreNear(place.Rotation * vec3(0, 1, 0), {0, 0, 1}, 1e-5f));
	CHECK(AreNear(vec3(Modelling::BoxOf(MeshOf("Polygon")).Size()), {2, 1, 2}, 1e-5f));
}

TEST_CASE_FIXTURE(ModelFixture, "A wall is drawn as a path, and its points can be moved until it is accepted")
{
	Click("Modelling/Extrude Path");
	ClickOn({-2, 0, 0});
	ClickOn({1, 0, 0});
	ClickOn({1, 0, 2});
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	ClickOn({1, 0, 2.5f});
	Press(ImGuiKey_Enter); // Ends the line,
	CHECK(Names().empty());
	Drag(At({1, 0, 2.5f}), At({1, 0, 1.5f}));
	Press(ImGuiKey_Enter); // and accepts what was made of it.
	const Modelling::Extent box = Modelling::BoxOf(MeshOf("Path"));
	const vec3 at = PlaceOfThing("Path").Position;
	CHECK(AreNear(at + vec3(box.Min), {-2, 0, -0.1f}, 1e-4f));
	CHECK(AreNear(at + vec3(box.Max), {1.1f, 3, 1.5f}, 1e-4f));
	// Seen from its edge nothing can be drawn on the ground, but on the plane that one looks at.
	Run("View.Set", R"({"From": [0, 1, 20], "At": [0, 1, 0], "IsOrthographic": true})");
	Rest();
	Click("Modelling/Extrude Path");
	ClickOn({3, 1, 0});
	ClickOn({5, 1, 0});
	Press(ImGuiKey_Enter);
	Press(ImGuiKey_Enter);
	CHECK(AreNear(PlaceOfThing("Path 2").Rotation * vec3(0, 1, 0), {0, 0, 1}, 1e-5f));
}

TEST_CASE_FIXTURE(ModelFixture, "An outline beside an axis is turned round it")
{
	Click("Modelling/Revolve Path");
	ClickOn({0.1f, 0, 0.1f}); // The axis.
	// The plane through it that is turned to the eye.
	const vec3 out = vec3(1, 0, -1) / std::sqrt(2.0f);
	ClickOn(out);
	ClickOn(out + vec3(0, 2, 0));
	Press(ImGuiKey_Enter);
	Press(ImGuiKey_Enter);
	CHECK(AreNear(PlaceOfThing("Revolved").Position, {0, 0, 0}, 1e-5f));
	const EditMesh& mesh = MeshOf("Revolved");
	CHECK(Modelling::IsClosed(mesh));
	CHECK_EQ(Modelling::BoxOf(mesh).Size().y, doctest::Approx(2));
	CHECK_EQ(Modelling::VolumeOf(mesh), doctest::Approx(2 * 3.14159).epsilon(0.02));
}

TEST_CASE_FIXTURE(ModelFixture, "A line is drawn, selected by a click, filled and revolved")
{
	Click("Modelling/Draw Spline");
	ClickOn({0, 0, 0});
	ClickOn({1, 0, 1});
	ClickOn({2, 0, 0});
	ClickOn({2, 0, 0}); // Again on the last one: that ends it.
	Press(ImGuiKey_Enter);
	REQUIRE(Names() == std::vector<std::string>{"Spline"});
	REQUIRE_EQ(LinesOf("Spline").Lines.size(), 1);
	CHECK_EQ(LinesOf("Spline").Lines[0].Knots.size(), 3);
	CHECK_EQ(PlaceOfThing("Spline").Position.y, doctest::Approx(0.02));
	const EntityId spline = Editor->Scene().IdOf(Named("Spline"));

	ClickOn({-2, 0, 2});
	CHECK(Editor->Selected().empty());
	ClickOn({1, 0.02f, 1});
	CHECK(Editor->Selected() == std::vector{spline});

	Click("Modelling/Mesh Splines");
	REQUIRE(Tools().InUse() == ToolId::MeshSplines);
	Click("Modelling/Keep Lines");
	const size_t steps = StepsDone();
	Click("Viewport/Accept");
	CHECK(Names() == std::vector<std::string>{"Tube"});
	CHECK(Modelling::IsClosed(MeshOf("Tube")));
	CHECK_EQ(StepsDone(), steps + 1);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK(Names() == std::vector<std::string>{"Spline"});

	Run("Selection.Set", With(R"({"Entities": [$1]})", {spline.ToText()}));
	Rest();
	Click("Modelling/Revolve Spline");
	CHECK(Tools().Handle());
	Click("Viewport/Accept");
	CHECK_FALSE(MeshOf("Revolved").IsEmpty());
}

TEST_CASE_FIXTURE(ModelFixture, "Handles are pulled while a point is put down, and points can be removed")
{
	Click("Modelling/Draw Spline");
	Click("Modelling/Curve");
	Click("Handles");
	Click("Modelling/Plane");
	ClickOn({0, 0, 0});
	Drag(At({1, 0, 0}), At({1, 0, 1}));
	ClickOn({2, 0, 0});
	Press(ImGuiKey_Enter);
	Click("Viewport/Point 1");
	Press(ImGuiKey_Delete);
	Press(ImGuiKey_Enter);
	const std::vector<SplineKnot> knots = LinesOf("Spline").Lines.at(0).Knots;
	REQUIRE_EQ(knots.size(), 2);
	CHECK_FALSE(knots[0].Corner);
	CHECK(AreNear(vec3(knots[0].Out), {0, 0, 1}));
	CHECK(AreNear(vec3(knots[0].In), {0, 0, -1}));
	CHECK(knots[1].Corner);
	CHECK_EQ(PlaceOfThing("Spline").Position.y, 0); // On a plane it lies in it.
}

TEST_CASE_FIXTURE(ModelFixture, "The edges of a face, or all of them, become lines")
{
	Click("Modelling/Box");
	ClickOn({0, 0, 0});
	Press(ImGuiKey_Enter);
	Click("Modelling/Extract Spline");
	REQUIRE(Tools().InUse() == ToolId::ExtractSpline);
	ClickOn({0, 1, 0}); // Its top.
	Press(ImGuiKey_Enter);
	REQUIRE_EQ(LinesOf("Spline").Lines.size(), 1);
	CHECK(LinesOf("Spline").Lines[0].IsClosed);
	CHECK_EQ(LinesOf("Spline").Lines[0].Knots.size(), 4);
	CHECK_EQ(PlaceOfThing("Spline").Position.y, doctest::Approx(1));

	Run("Selection.Set", With(R"({"Entities": [$1]})", {Editor->Scene().IdOf(Named("Box")).ToText()}));
	Rest();
	Click("Modelling/Extract Spline");
	Click("Modelling/One by One");
	const size_t steps = StepsDone();
	Click("Viewport/Accept");
	CHECK_EQ(StepsDone(), steps + 1);
	CHECK_EQ(Names().size(), 2 + 12);
	CHECK_EQ(Editor->Selected().size(), 12);
}

// --- the CubeGrid ---

struct CubeFixture : ModelFixture
{
	CubeFixture()
	{
		Click("Modelling/CubeGrid");
		REQUIRE(Tools().InUse() == ToolId::CubeGrid);
	}
	static constexpr ImGuiKeyChord Ctrl = ImGuiMod_Ctrl, Shift = ImGuiMod_Shift;
	void Undo(int times = 1)
	{
		for (int i = 0; i < times; i++)
			Press(Ctrl | ImGuiKey_Z);
	}
	void Redo(int times = 1)
	{
		for (int i = 0; i < times; i++)
			Press(Ctrl | ImGuiKey_Y);
	}
	void Accept() { Press(ImGuiKey_Enter); }
	void Key(ImGuiKeyChord key, int times = 1)
	{
		for (int i = 0; i < times; i++)
			Press(key);
	}
	void HoldKey(ImGuiKeyChord key, bool isDown)
	{
		Interface.MakeCurrent();
		ImGui::GetIO().AddKeyEvent(static_cast<ImGuiKey>(key), isDown);
		Step();
	}
	void DragOn(vec3 from, vec3 to) { Drag(At(from), At(to)); }
	double Volume(std::string_view name) const { return Modelling::VolumeOf(MeshOf(name)); }
	vec3 Size(std::string_view name) const { return vec3(Modelling::BoxOf(MeshOf(name)).Size()); }
	void PutBox(vec3 at)
	{
		Click("Modelling/Box");
		ClickOn(at);
		Accept();
		Click("Modelling/CubeGrid");
	}
};

TEST_CASE_FIXTURE(CubeFixture, "Cells are chosen, pulled out with E, pushed in with Q and slid")
{
	DragOn({-1.5f, 0, -1.5f}, {0.5f, 0, 0.5f}); // Three by three.
	CHECK(Has("Viewport/Chosen Cells"));
	Key(ImGuiKey_E, 2);
	Key(Shift | ImGuiKey_Q);
	Key(ImGuiKey_Q); // Out of the layer below; the upper one is left hollow.
	Undo();
	Key(Shift | ImGuiKey_E);
	CHECK_EQ(Modelling::VolumeOf(*Tools().Preview()->Bodies.at(0).Mesh.Content), doctest::Approx(18));
	ClickOn({-1.5f, 2, -0.5f});
	Key(Ctrl | ImGuiKey_Q); // Cells of half a metre, and what is chosen stays.
	Key(ImGuiKey_E);
	Accept();
	REQUIRE(Names() == std::vector<std::string>{"CubeGrid"});
	CHECK_EQ(LastStep(), "Make CubeGrid");
	CHECK_EQ(StepsDone(), 1);
	CHECK_EQ(Volume("CubeGrid"), doctest::Approx(18.5));
	CHECK(AreNear(Size("CubeGrid"), {3, 2.5f, 3}));
	CHECK(AreNear(PlaceOfThing("CubeGrid").Position, {-0.5f, 0, -0.5f}));
	CHECK(Modelling::IsClosed(MeshOf("CubeGrid")));
}

TEST_CASE_FIXTURE(CubeFixture, "With Ctrl what is chosen is pulled by the pointer, and Esc takes it back")
{
	DragOn({-1.5f, 0, -1.5f}, {0.5f, 0, 0.5f});
	HoldKey(ImGuiMod_Ctrl, true);
	Drag(At({-0.5f, 0, -0.5f}), At({-0.5f, 3.1f, -0.5f}));
	CHECK_EQ(Modelling::VolumeOf(*Tools().Preview()->Bodies.at(0).Mesh.Content), doctest::Approx(27));
	MoveTo(At({-1.5f, 3, -1.5f}));
	Button(true);
	MoveTo(At({-1.5f, 2.5f, -1.5f}));
	MoveTo(At({-1.5f, 1.4f, -1.5f}));
	CHECK_LT(Modelling::VolumeOf(*Tools().Preview()->Bodies.at(0).Mesh.Content), 20);
	Press(ImGuiKey_Escape);
	Button(false);
	HoldKey(ImGuiMod_Ctrl, false);
	Accept();
	CHECK_EQ(Volume("CubeGrid"), doctest::Approx(27));
	CHECK(AreNear(Size("CubeGrid"), {3, 3, 3}));
}

TEST_CASE_FIXTURE(CubeFixture, "In the corner mode only the chosen corners go, and Esc leaves all as it was")
{
	DragOn({-1.5f, 0, -1.5f}, {0.5f, 0, 0.5f});
	Key(ImGuiKey_E);
	Key(ImGuiKey_Z);
	ClickOn({1, 1, -0.5f}); // A side: its two corners.
	Key(ImGuiKey_E, 2);
	CHECK(Tools().IsReady());
	Key(ImGuiKey_Z);
	CHECK_FALSE(Has("Viewport/Corner 1"));
	const double ramp = 9 + 9; // As much again as the plate: half of two metres.
	CHECK_EQ(Modelling::VolumeOf(*Tools().Preview()->Bodies.at(0).Mesh.Content), doctest::Approx(ramp));

	Key(ImGuiKey_Z);
	Click("Viewport/Corner 1");
	Key(ImGuiKey_E);
	Press(ImGuiKey_Escape);
	CHECK_FALSE(Has("Viewport/Corner 1"));
	CHECK_EQ(Modelling::VolumeOf(*Tools().Preview()->Bodies.at(0).Mesh.Content), doctest::Approx(ramp));
	// Accepting applies what is pulled.
	Undo();
	Accept();
	CHECK_GT(Volume("CubeGrid"), ramp);
	CHECK(Modelling::IsClosed(MeshOf("CubeGrid")));

	// A box round them all takes them all.
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Click("Modelling/CubeGrid");
	DragOn({-0.5f, 0, -0.5f}, {0.5f, 0, 0.5f});
	Key(ImGuiKey_Z);
	const ImVec2 left = At({-1, 0, 1}), right = At({1, 0, -1}), near = At({1, 0, 1}), far = At({-1, 0, -1});
	Drag({left.x - 30, far.y - 30}, {right.x + 30, near.y + 30});
	Key(ImGuiKey_E, 2);
	Key(ImGuiKey_Q);
	Accept();
	CHECK(AreNear(Size("CubeGrid"), {2, 1, 2}));
}

TEST_CASE_FIXTURE(CubeFixture, "What is chosen stays where it is while the cells get larger and smaller")
{
	DragOn({-1.5f, 0, 1.5f}, {2.5f, 0, -2.5f}); // Five by five: from -2 to 3, and from -3 to 2.
	Key(ImGuiKey_E, 3);
	ClickOn({0.5f, 3, 0.5f});
	Key(Ctrl | ImGuiKey_E, 2);
	Key(Ctrl | ImGuiKey_Q, 3);
	Key(Ctrl | ImGuiKey_E, 2);
	Key(ImGuiKey_E); // One by one, and two metres high.
	CHECK_EQ(Modelling::VolumeOf(*Tools().Preview()->Bodies.at(0).Mesh.Content), doctest::Approx(77));
	// Corners that were pulled go on in larger and smaller steps.
	Key(Ctrl | ImGuiKey_Q);
	ClickOn({0.5f, 1.5f, 2}); // On its front.
	Key(ImGuiKey_Z);
	REQUIRE(Has("Viewport/Corner 1"));
	Click("Viewport/Corner 1");
	Key(ImGuiKey_E);
	Key(Ctrl | ImGuiKey_Q);
	Key(ImGuiKey_E);
	Press(ImGuiKey_Escape);
	Undo();
	Key(ImGuiKey_Z);
	Accept();
	CHECK(Modelling::IsClosed(MeshOf("CubeGrid")));
	CHECK_EQ(Modelling::BoxOf(MeshOf("CubeGrid")).Size().z, doctest::Approx(6.5));
}

TEST_CASE_FIXTURE(CubeFixture, "A house with a door, a window and a slanting roof is built, and half of that undone")
{
	Editor->View().LookAt({4, 7, 9}, {0, 1, 0});
	Rest();
	DragOn({-1.5f, 0, 1.5f}, {2.5f, 0, -1.5f}); // From -2 to 3.
	Key(ImGuiKey_E, 3);
	Key(Ctrl | ImGuiKey_Q, 2);
	DragOn({-1.65f, 3, 1.65f}, {2.65f, 3, -1.65f}); // All but the walls.
	Key(Ctrl | ImGuiKey_E, 2);
	Key(ImGuiKey_Q, 2);
	Key(Ctrl | ImGuiKey_Q);
	Key(ImGuiKey_Q);
	Key(Ctrl | ImGuiKey_Q);
	Key(ImGuiKey_Q);
	DragOn({-0.4f, 2.1f, 2}, {0.4f, 0.3f, 2});
	Key(ImGuiKey_Q);
	Undo(2);
	Redo(2);
	DragOn({1.1f, 2.1f, 2}, {2.4f, 1.3f, 2});
	Key(ImGuiKey_Q);
	DragOn({-1.9f, 3, 1.9f}, {2.9f, 3, -1.9f});
	Key(ImGuiKey_E);
	Key(ImGuiKey_Z);
	ClickOn({0.5f, 3.25f, -2});
	Key(Ctrl | ImGuiKey_E);
	Key(ImGuiKey_E, 2);
	Press(ImGuiKey_Escape); // The corners are as they were,
	Press(ImGuiKey_Escape); // nothing is chosen,
	Press(ImGuiKey_Escape); // and it is cancelled.
	Undo(3);
	Key(ImGuiKey_Z);
	Accept();
	CHECK(AreNear(Size("CubeGrid"), {5, 4.25f, 4}));
	// Walls and floor, less a door and a window, and the roof with a wedge on it.
	const double walls = 5 * 4 * 3 - 4.5 * 3.5 * 2.75 - 1 * 2 * 0.25 - 1.5 * 1 * 0.25;
	CHECK_EQ(Volume("CubeGrid"), doctest::Approx(walls + 5 * 4 * 0.25 + 5 * 4 * 1 / 2.0));
	CHECK(Modelling::IsClosed(MeshOf("CubeGrid")));
	CHECK_EQ(StepsDone(), 1);
}

TEST_CASE_FIXTURE(CubeFixture, "It goes on with a mesh that is selected, until nothing of it is left")
{
	Press(ImGuiKey_Escape);
	PutBox({0, 0, 0});
	const EntityId box = Editor->Scene().IdOf(Named("Box"));
	ClickOn({0.1f, 1, 0.1f});
	Key(ImGuiKey_E, 2);
	const size_t steps = StepsDone();
	Accept();
	CHECK_EQ(LastStep(), "CubeGrid on Box");
	CHECK_EQ(StepsDone(), steps + 1);
	CHECK_EQ(Volume("Box"), doctest::Approx(3));
	CHECK(AreNear(PlaceOfThing("Box").Position, {0, 0, 0})); // It stays where it was.
	CHECK(Editor->Selected() == std::vector{box});

	Click("Modelling/CubeGrid");
	ClickOn({0.1f, 3, 0.1f});
	Key(ImGuiKey_Q, 3);
	Accept();
	CHECK(Names().empty());
	CHECK_EQ(LastStep(), "Delete Box");
	Undo();
	CHECK_EQ(Volume("Box"), doctest::Approx(3));
}

TEST_CASE_FIXTURE(
	CubeFixture, "What was built on a mesh goes along when that is moved, and is put aside when it is gone")
{
	Press(ImGuiKey_Escape);
	PutBox({0, 0, 0});
	const EntityId box = Editor->Scene().IdOf(Named("Box"));
	ClickOn({0.1f, 1, 0.1f});
	Key(ImGuiKey_E);
	Run("Entity.Rename", With(R"({"Entity": $1, "Name": "Tower"})", {box.ToText()}));
	Rest();
	Click("Modelling/Pull");
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "Transform", "Values": {"Position": [2, 0, 0]}})", {box.ToText()}));
	Rest();
	CHECK(Tools().IsReady());
	Click("Modelling/Pull");
	const auto top = [&] { return Modelling::BoxOf(*Tools().Preview()->Bodies.at(0).Mesh.Content).Max; };
	CHECK(AreNear(vec3(top()), {2.5f, 4, 0.5f}));

	// The steps of the scene and those of the tool are undone in the order they were made.
	Undo();
	CHECK(AreNear(vec3(top()), {2.5f, 3, 0.5f}));
	Undo();
	CHECK(AreNear(vec3(top()), {0.5f, 3, 0.5f}));
	Undo();
	CHECK(AreNear(vec3(top()), {0.5f, 2, 0.5f}));
	Undo();
	CHECK(Names() == std::vector<std::string>{"Box"});
	Undo(2);
	CHECK_FALSE(Has("Viewport/Chosen Cells"));
	CHECK_FALSE(Names().empty());
	Undo();
	CHECK(Names().empty());
	CHECK(Tools().InUse() == ToolId::CubeGrid);
	Redo();
	CHECK(Names() == std::vector<std::string>{"Box"});
	Redo(6);
	CHECK(AreNear(vec3(top()), {2.5f, 4, 0.5f}));
	Accept();
	CHECK_EQ(Volume("Tower"), doctest::Approx(4));
	CHECK(AreNear(PlaceOfThing("Tower").Position, {2, 0, 0}));

	// Deleted from elsewhere, with something built: that comes back with it.
	Click("Modelling/CubeGrid");
	ClickOn({2.1f, 4, 0.1f});
	Key(ImGuiKey_E);
	Run("Entity.Delete", With(R"({"Entities": [$1]})", {box.ToText()}));
	Rest();
	CHECK_FALSE(Tools().IsReady());
	Undo();
	Rest();
	CHECK(Tools().IsReady());
	Accept();
	CHECK_EQ(Volume("Tower"), doctest::Approx(5));
}

TEST_CASE_FIXTURE(CubeFixture, "A cancelled one comes back with all its steps")
{
	DragOn({-1.5f, 0, -1.5f}, {0.5f, 0, 0.5f});
	Key(ImGuiKey_E, 3);
	Press(ImGuiKey_Escape); // Nothing is chosen,
	Press(ImGuiKey_Escape); // and then it is cancelled.
	CHECK(Tools().InUse() == ToolId::None);
	CHECK(Names().empty());
	Undo();
	REQUIRE(Tools().InUse() == ToolId::CubeGrid);
	Undo(2); // The choice comes back, and one layer goes.
	Accept();
	CHECK_EQ(Volume("CubeGrid"), doctest::Approx(18));
}

TEST_CASE_FIXTURE(CubeFixture, "The grid is put on a slope, turned by the gizmo and taken from another mesh")
{
	// A ramp, and a cube that stands square on it.
	DragOn({-1.5f, 0, -1.5f}, {0.5f, 0, 0.5f});
	Key(ImGuiKey_E);
	Key(ImGuiKey_Z);
	ClickOn({1, 1, -0.5f});
	Key(ImGuiKey_E);
	Key(ImGuiKey_Z);
	const vec3 on(-0.5f, 1.5f, -0.5f);
	HoldKey(ImGuiMod_Ctrl, true);
	MoveTo(At(on));
	Button(true, 2);
	Button(false, 2);
	HoldKey(ImGuiMod_Ctrl, false);
	ClickOn(on);
	const double before = Modelling::VolumeOf(*Tools().Preview()->Bodies.at(0).Mesh.Content);
	Key(ImGuiKey_E);
	CHECK_EQ(Modelling::VolumeOf(*Tools().Preview()->Bodies.at(0).Mesh.Content), doctest::Approx(before + 1));
	Click("Modelling/Accept and Start New");
	CHECK(Names() == std::vector<std::string>{"CubeGrid"});
	REQUIRE(Tools().InUse() == ToolId::CubeGrid);

	// The next one is not the same mesh, and stands on the same grid.
	CHECK_FALSE(Tools().Handle());
	Key(ImGuiKey_R);
	REQUIRE(Tools().Handle());
	CHECK_GT(std::abs(Tools().Handle()->Place.Rotation.z), 0.1f);
	Key(ImGuiKey_R);

	Press(ImGuiKey_Escape);
	Run("Mesh.MakeForm", R"({"Form": "Box", "Name": "Turned", "Position": [2.5, 0, 2.5], "Rotation": [0, 30, 0]})");
	Editor->Select({});
	Rest();
	Click("Modelling/CubeGrid");
	Click("Modelling/Reset from a Shape");
	ClickOn({2.5f, 1, 2.5f});
	Key(ImGuiKey_R);
	CHECK(AreNear(ToEulerDegrees(Tools().Handle()->Place.Rotation), {0, 30, 0}, 0.01f));
	Key(ImGuiKey_R);
	ClickOn({2.5f, 1, 2.5f});
	Key(ImGuiKey_E);
	Accept();
	CHECK_EQ(Names().size(), 3);
	CHECK(AreNear(PlaceOfThing("CubeGrid 2").Position, {2.5f, 1, 2.5f}, 1e-3f));
	CHECK(AreNear(Size("CubeGrid 2"), {1, 1, 1}, 1e-3f));
}

TEST_CASE_FIXTURE(CubeFixture, "New cubes have the material that is set then")
{
	const std::string brick = Run("Asset.Create", R"({"Path": "Brick.material"})").Find("Asset")->AsString();
	ClickOn({0.5f, 0, 0.5f});
	Key(ImGuiKey_E);
	Click("Modelling/Options"); // Folded, so that what is below them comes into sight.
	Click("Modelling/Grid");
	Rest();
	Click("Modelling/Grid###asset");
	Click(brick); // The Content Browser has one of that name too.
	ClickOn({1.5f, 0, 0.5f});
	Key(ImGuiKey_E);
	Accept();
	const std::vector<AssetId>& materials = Editor->Scene().TryGet<MeshRenderer>(Named("CubeGrid"))->Materials;
	REQUIRE_EQ(materials.size(), 2);
	CHECK_FALSE(materials[0]);
	CHECK_EQ(materials[1].ToText(), brick);
	std::array<int, 2> triangles{};
	for (const EditTriangle& triangle : MeshOf("CubeGrid").Triangles)
		triangles[triangle.Material]++;
	CHECK_GT(triangles[0], 0);
	CHECK_GT(triangles[1], 0);
}

// Those that follow look from the other side, at the fronts that face -X and -Z.
struct CubeFixture2 : CubeFixture
{
	CubeFixture2()
	{
		Editor->View().LookAt({-5, 8, -9}, {0.5f, 0, 0});
		Rest();
	}
	bool Says(const char* words) const { return Has(std::string("Viewport/") + words); }
	void Set(const char* field, const char* value)
	{
		Click(std::string("Modelling/") + field);
		Press(Ctrl | ImGuiKey_A);
		Type(value);
		Press(ImGuiKey_Enter);
	}
	void ShiftClick(vec3 at)
	{
		HoldKey(ImGuiMod_Shift, true);
		ClickOn(at);
		HoldKey(ImGuiMod_Shift, false);
	}
	void ToTheGrid() { Click("Modelling/CubeGrid"); } // From another tool.
	void OnlyTheGrid()                                // Its settings, without what stands over them.
	{
		Click("Modelling/Shapes");
		Rest();
	}
	double Built() { return Modelling::VolumeOf(*Tools().Preview()->Bodies.at(0).Mesh.Content); }
};

TEST_CASE_FIXTURE(CubeFixture2, "The words beside what is chosen count it as one sees it")
{
	DragOn({-1.5f, 0, -2.5f}, {2.5f, 0, -0.5f});
	CHECK(Says("5 × 3 | 1 m"));
	Key(ImGuiKey_E, 3);
	DragOn({-0.5f, 1.5f, -3}, {-0.5f, 0.5f, -3});
	CHECK(Says("1 × 2 | 1 m"));
	DragOn({-2, 1.5f, -1.5f}, {-2, 0.5f, -1.5f});
	CHECK(Says("1 × 2 | 1 m"));
	DragOn({-2, 1.5f, -2.5f}, {-2, 1.5f, -0.5f});
	CHECK(Says("3 × 1 | 1 m"));

	Key(ImGuiKey_Z);
	CHECK(Has("Viewport/Corner 1"));
	Press(ImGuiKey_G); // Nothing but the picture.
	Rest();
	CHECK_FALSE(Has("Viewport/Corner 1"));
	CHECK_FALSE(Says("3 × 1 | 1 m"));
	Press(ImGuiKey_G);
	Rest();
	CHECK(Has("Viewport/Corner 1"));
}

TEST_CASE_FIXTURE(CubeFixture2, "Sizes: on a turned grid, between the two rows, with Shift and with corners")
{
	SUBCASE("turned")
	{
		OnlyTheGrid();
		Set("Rotation Y", "34");
		const auto turned = [](float x, float y, float z) { return FromEulerDegrees({0, 34, 0}) * vec3(x, y, z); };
		DragOn(turned(0.5f, 0, -1.5f), turned(2.5f, 0, 0.5f));
		Key(ImGuiKey_E, 3);
		Key(Ctrl | ImGuiKey_Q);
		ClickOn(turned(1.75f, 3, 0.25f));
		ShiftClick(turned(0.75f, 3, -0.25f));
		CHECK(Says("3 × 2 | 50 cm"));
		Key(Ctrl | ImGuiKey_E, 3);
		Key(Ctrl | ImGuiKey_Q, 3);
		CHECK(Says("3 × 2 | 50 cm"));
		const double before = Built();
		Key(Ctrl | ImGuiKey_E);
		Key(ImGuiKey_E);
		CHECK_EQ(Built(), doctest::Approx(before + 1.5));
		Accept();
		CHECK_EQ(ToEulerDegrees(PlaceOfThing("CubeGrid").Rotation).y, doctest::Approx(34).epsilon(1e-4));
	}
	SUBCASE("from halves to tenths")
	{
		ClickOn({0.5f, 0, -0.5f});
		Key(ImGuiKey_E);
		OnlyTheGrid();
		MoveTo(At({0.5f, 1, -0.5f}));
		Key(Ctrl | ImGuiKey_Q, 3);
		ClickOn({0.55f, 1, -0.45f});
		CHECK(Says("1 × 1 | 12.5 cm"));
		Click("Modelling/Power of Two Sizes");
		CHECK(Says("1.25 × 1.25 | 10 cm"));
		Key(Ctrl | ImGuiKey_E);
		Key(ImGuiKey_E);
		Click("Modelling/Power of Two Sizes");
		Key(ImGuiKey_E);
		Accept();
		CHECK_GT(Volume("CubeGrid"), 1.005);
		CHECK_LT(Volume("CubeGrid"), 1.02);
		CHECK(Modelling::IsClosed(MeshOf("CubeGrid")));
	}
	SUBCASE("chosen with one size and up to a cell of another")
	{
		DragOn({-1.5f, 0, -2.5f}, {2.5f, 0, 1.5f});
		Key(ImGuiKey_E);
		ClickOn({-0.5f, 1, -1.5f});
		Key(Ctrl | ImGuiKey_Q);
		ShiftClick({0.75f, 1, -0.25f});
		CHECK(Says("4 × 4 | 50 cm"));
		Key(Ctrl | ImGuiKey_E, 2);
		ShiftClick({1.5f, 1, 0.5f});
		CHECK(Says("1.5 × 2 | 2 m"));
		Key(ImGuiKey_E);
		Accept();
		CHECK_EQ(Volume("CubeGrid"), doctest::Approx(49));
	}
	SUBCASE("corners that are pulled in steps of several sizes")
	{
		DragOn({-1.5f, 0, -2.5f}, {2.5f, 0, 1.5f});
		Key(ImGuiKey_E);
		Key(ImGuiKey_Z);
		Click("Viewport/Corner 1");
		Key(ImGuiKey_E);
		Key(Ctrl | ImGuiKey_E);
		Key(ImGuiKey_E);
		Key(Ctrl | ImGuiKey_Q, 2);
		Key(ImGuiKey_E);
		Press(ImGuiKey_Escape);
		CHECK(Says("10 × 10 | 50 cm"));
		CHECK_EQ(Built(), doctest::Approx(25));
		Undo();
		Key(ImGuiKey_Z);
		Accept();
		CHECK_EQ(Size("CubeGrid").y, doctest::Approx(1 + 1 + 2 + 0.5));
		CHECK_EQ(Volume("CubeGrid"), doctest::Approx(25 + 25 * 3.5 / 3));
	}
}

TEST_CASE_FIXTURE(
	CubeFixture2, "It goes on with a sphere, with stairs and with what it made itself, but not with a flat mesh")
{
	Press(ImGuiKey_Escape);
	SUBCASE("sphere")
	{
		Click("Modelling/Sphere");
		ClickOn({0.5f, 0, -1});
		Set("Radius", "1.5");
		Accept();
		ToTheGrid();
		const double before = Volume("Sphere");
		Key(Ctrl | ImGuiKey_Q);
		ClickOn({-0.2f, 2.2f, -1.6f});
		Key(ImGuiKey_E, 2);
		CHECK_GT(Built(), before + 0.1);
		Undo(2);
		Key(ImGuiKey_Q, 4);
		Accept();
		CHECK_LT(Volume("Sphere"), before - 0.3);
		CHECK(Modelling::IsClosed(MeshOf("Sphere")));
		CHECK_EQ(StepsDone(), 2);
	}
	SUBCASE("stairs")
	{
		Click("Modelling/Stairs");
		ClickOn({0.5f, 0, -1});
		Accept();
		ToTheGrid();
		const double before = Volume("Stairs");
		Key(Ctrl | ImGuiKey_Q, 2);
		ClickOn({0.6f, Size("Stairs").y, PlaceOfThing("Stairs").Position.z - Size("Stairs").z / 2 + 0.1f});
		Key(ImGuiKey_E, 2);
		Accept();
		CHECK_GT(Volume("Stairs"), before + 0.02);
		CHECK(Modelling::IsClosed(MeshOf("Stairs")));
	}
	SUBCASE("a ramp")
	{
		ToTheGrid();
		DragOn({-1.5f, 0, -2.5f}, {2.5f, 0, 1.5f});
		Key(ImGuiKey_E);
		Key(ImGuiKey_Z);
		ClickOn({3, 1, -0.5f});
		Key(ImGuiKey_E, 2);
		Accept();
		CHECK_EQ(Volume("CubeGrid"), doctest::Approx(50));
		ToTheGrid();
		ClickOn({0.5f, 0.5f, -3});
		Key(ImGuiKey_E);
		Accept();
		CHECK_EQ(Volume("CubeGrid"), doctest::Approx(51));
		CHECK(AreNear(PlaceOfThing("CubeGrid").Position, {0.5f, 0, -0.5f}));
		CHECK_EQ(StepsDone(), 2);
	}
	SUBCASE("a flat mesh")
	{
		Click("Modelling/Rectangle");
		ClickOn({0.5f, 0, -1});
		Set("Width", "4");
		Set("Depth", "4");
		Accept();
		ToTheGrid();
		ClickOn({0.5f, 0, -0.5f});
		Key(ImGuiKey_E, 2);
		Accept();
		CHECK_EQ(MeshOf("Rectangle").Triangles.size(), 2);
		CHECK_EQ(Volume("CubeGrid"), doctest::Approx(2));
	}
}

TEST_CASE_FIXTURE(CubeFixture2, "Choosing is a step, sliding is one, and all goes back and on in its order")
{
	DragOn({-1.5f, 0, -2.5f}, {2.5f, 0, 1.5f});
	Key(ImGuiKey_E, 2);
	SUBCASE("chosen cells")
	{
		ClickOn({-0.5f, 2, -1.5f});
		ShiftClick({1.5f, 2, 0.5f});
		CHECK(Says("3 × 3 | 1 m"));
		Key(Shift | ImGuiKey_E);
		Key(ImGuiKey_T);
		Undo(2);
		CHECK(Says("3 × 3 | 1 m"));
		Key(ImGuiKey_E);
		Undo(2);
		CHECK(Says("1 × 1 | 1 m"));
		Redo();
		Key(ImGuiKey_E);
		Press(ImGuiKey_Escape);
		CHECK_FALSE(Has("Viewport/Chosen Cells"));
		Undo();
		CHECK(Says("3 × 3 | 1 m"));
		Accept();
		CHECK_EQ(Volume("CubeGrid"), doctest::Approx(59));
	}
	SUBCASE("corners")
	{
		Key(ImGuiKey_Z);
		Click("Viewport/Corner 3");
		Key(ImGuiKey_E);
		Press(ImGuiKey_Escape);
		Undo();
		CHECK(Has("Viewport/Corner 3"));
		Undo(3);
		CHECK_FALSE(Has("Viewport/Corner 3"));
		Accept();
		CHECK_EQ(Volume("CubeGrid"), doctest::Approx(50));
	}
	SUBCASE("cancelled, begun again and brought back")
	{
		Key(ImGuiKey_E);
		Press(ImGuiKey_Escape);
		Press(ImGuiKey_Escape);
		CHECK_FALSE(Has("Viewport/Cancel"));
		Undo();
		CHECK(Has("Viewport/Accept"));
		Undo();
		CHECK(Says("5 × 5 | 1 m"));
		Undo();
		Press(ImGuiKey_Escape);
		Press(ImGuiKey_Escape);
		ToTheGrid();
		Undo(2);
		Accept();
		CHECK_EQ(Volume("CubeGrid"), doctest::Approx(50));
		CHECK_EQ(StepsDone(), 1);
	}
	SUBCASE("cancelled, and something else done since, which is undone first")
	{
		Press(ImGuiKey_Escape);
		Press(ImGuiKey_Escape);
		Click("Modelling/Box");
		ClickOn({0.5f, 0, 0.5f});
		Accept();
		Undo();
		CHECK(Names().empty());
		CHECK_FALSE(Has("Viewport/Cancel"));
		Undo(2); // The CubeGrid is back, and what was chosen in it.
		CHECK(Says("5 × 5 | 1 m"));
		Accept();
		CHECK(Names() == std::vector<std::string>{"CubeGrid"});
		CHECK_EQ(Volume("CubeGrid"), doctest::Approx(50));
	}
}

TEST_CASE_FIXTURE(CubeFixture2, "What it works on is taken away and brought back, in all the ways there are")
{
	Press(ImGuiKey_Escape);
	PutBox({0.5f, 0, -0.5f});
	const vec3 top(0.5f, 1, -0.5f);
	SUBCASE("cancelled")
	{
		ClickOn(top);
		Key(ImGuiKey_E, 2);
		Press(ImGuiKey_Escape);
		Press(ImGuiKey_Escape);
		CHECK_EQ(Volume("Box"), doctest::Approx(1));
		Undo(3); // It comes back, then what was chosen, and one step is taken away.
		Accept();
		CHECK_EQ(Volume("Box"), doctest::Approx(2));
		CHECK_EQ(StepsDone(), 2);
	}
	SUBCASE("in the History")
	{
		ClickOn(top);
		Key(ImGuiKey_E, 2);
		const std::string made = LastStep();
		ClickTab("History");
		Rest();
		Click("History/As it was opened");
		Rest();
		CHECK(Names().empty());
		CHECK_FALSE(Has("Viewport/Chosen Cells"));
		Click("History/" + made);
		Rest();
		CHECK(Has("Viewport/Chosen Cells"));
		Click("Viewport/Accept");
		CHECK_EQ(Volume("Box"), doctest::Approx(3));
	}
	SUBCASE("an earlier form of it")
	{
		ClickOn(top);
		Key(ImGuiKey_E);
		Accept();
		ToTheGrid();
		ClickOn({0.5f, 2, -0.5f});
		Key(ImGuiKey_E, 2);
		Undo(4);
		CHECK_EQ(Volume("Box"), doctest::Approx(1));
		Redo(4);
		Accept();
		CHECK_EQ(Volume("Box"), doctest::Approx(4));
	}
	SUBCASE("left while it is gone")
	{
		ClickOn(top);
		Key(ImGuiKey_E, 2);
		Undo(4);
		CHECK(Names().empty());
		Press(ImGuiKey_Escape);
		CHECK_FALSE(Has("Viewport/Cancel"));
		Redo();
		CHECK(Names() == std::vector<std::string>{"Box"});
	}
	SUBCASE("and something else begun instead")
	{
		ClickOn(top);
		Key(ImGuiKey_E, 2);
		Undo(4);
		ClickOn({0.5f, 0, -0.5f});
		Key(ImGuiKey_E);
		Accept();
		CHECK(Names() == std::vector<std::string>{"CubeGrid"});
		CHECK_EQ(Volume("CubeGrid"), doctest::Approx(1));
		CHECK_EQ(StepsDone(), 1);
	}
	SUBCASE("hidden while it is worked on")
	{
		Press(ImGuiKey_Escape);
		Press(ImGuiKey_H);
		REQUIRE(Editor->IsHidden(Named("Box")));
		ToTheGrid();
		ClickOn(top);
		Key(ImGuiKey_E);
		Accept();
		CHECK_EQ(Volume("Box"), doctest::Approx(2));
	}
}

TEST_CASE_FIXTURE(CubeFixture2, "The buttons and options do what they say, and the gizmo moves the grid")
{
	SUBCASE("buttons")
	{
		ClickOn({1.5f, 0, -0.5f});
		for (int i = 0; i < 3; i++)
			Click("Modelling/Pull");
		Click("Modelling/Slide Back");
		Click("Modelling/Flip");
		Click("Modelling/Push");
		Accept();
		CHECK_EQ(Volume("CubeGrid"), doctest::Approx(2));
		CHECK_EQ(StepsDone(), 1);
	}
	SUBCASE("options")
	{
		ClickOn({1.5f, 0, -0.5f});
		Key(ImGuiKey_E);
		OnlyTheGrid();
		Click("Modelling/Power of Two Sizes");
		Key(Ctrl | ImGuiKey_Q);
		Click("Modelling/Hit Unrelated Geometry");
		Set("Blocks per Step", "2");
		ClickOn({1.55f, 1, -0.45f});
		CHECK(Says("1 × 1 | 50 cm"));
		Key(ImGuiKey_E);
		Accept();
		CHECK_EQ(Volume("CubeGrid"), doctest::Approx(1 + 0.25));
		CHECK_EQ(Size("CubeGrid").y, doctest::Approx(2));
	}
	SUBCASE("gizmo")
	{
		DragOn({0.5f, 0, -0.5f}, {2.5f, 0, 1.5f});
		Key(ImGuiKey_E);
		Key(ImGuiKey_R);
		Rest();
		REQUIRE(Has("Viewport/Move X"));
		REQUIRE(Has("Viewport/Rotate Y"));
		const ImVec2 ring = PlaceOf("Viewport/Rotate Y");
		Drag(ring, {ring.x + 60, ring.y});
		CHECK_GT(std::abs(ToEulerDegrees(Tools().Handle()->Place.Rotation).y), 5);
		const ImVec2 arrow = PlaceOf("Viewport/Move Z");
		Drag(arrow, {arrow.x - 60, arrow.y + 30});
		CHECK_GT(glm::length(Tools().Handle()->Place.Position), 0.2f);
		Undo(2);
		CHECK_LT(std::abs(ToEulerDegrees(Tools().Handle()->Place.Rotation).y), 0.01f);
		Key(ImGuiKey_R);
		CHECK_FALSE(Has("Viewport/Move X"));
		Key(ImGuiKey_E);
		Accept();
		CHECK_EQ(Volume("CubeGrid"), doctest::Approx(18));
	}
	SUBCASE("very far away")
	{
		ClickOn({0.5f, 0, -0.5f});
		OnlyTheGrid();
		Set("Position X", "1e30");
		Set("Position Z", "-1e30");
		Key(ImGuiKey_E);
		Click("Viewport/Accept");
		CHECK_EQ(Volume("CubeGrid"), doctest::Approx(1).epsilon(0.01));
		CHECK(std::isfinite(PlaceOfThing("CubeGrid").Position.x));
	}
	SUBCASE("looked round while cells are chosen")
	{
		DragOn({0.5f, 0, -0.5f}, {1.5f, 0, 0.5f});
		Key(ImGuiKey_E, 2);
		const vec3 from = Editor->View().Eye({}).Position;
		HoldKey(ImGuiMod_Alt, true);
		const ImVec2 middle = Picture().GetCenter();
		Drag(middle, {middle.x + 160, middle.y + 20});
		HoldKey(ImGuiMod_Alt, false);
		CHECK_GT(glm::length(vec3(Editor->View().Eye({}).Position) - from), 0.5f);
		CHECK(Has("Viewport/Chosen Cells"));
		CHECK_EQ(Built(), doctest::Approx(8));
	}
}

TEST_CASE_FIXTURE(CubeFixture2, "A large house is undone to nothing and done again")
{
	Editor->View().LookAt({-8, 10, -11}, {0.5f, 1, 0});
	Rest();
	DragOn({-1.5f, 0, -1.5f}, {3.5f, 0, 1.5f});
	Key(ImGuiKey_E, 4);
	Key(Ctrl | ImGuiKey_Q, 2);
	DragOn({-1.65f, 4, -1.65f}, {3.65f, 4, 1.65f});
	Key(Ctrl | ImGuiKey_E, 2);
	Key(ImGuiKey_Q, 3);
	Key(Ctrl | ImGuiKey_Q, 2);
	Key(ImGuiKey_Q);
	DragOn({0.6f, 2.6f, -2}, {1.4f, 0.9f, -2}); // A door,
	Key(ImGuiKey_Q);
	DragOn({-1.4f, 2.6f, -2}, {-0.4f, 1.9f, -2}); // windows,
	Key(ImGuiKey_Q);
	DragOn({-2, 2.6f, -0.4f}, {-2, 1.9f, 0.4f});
	Key(ImGuiKey_Q);
	for (int i = 0; i < 3; i++) // and steps to the door.
	{
		const float height = 0.25f * float(i), z = -2.65f + 0.25f * float(i);
		DragOn({0.4f, height, z}, {1.6f, height, -2.1f});
		Key(ImGuiKey_E);
	}
	DragOn({-1.9f, 4, -1.9f}, {3.9f, 4, 1.9f});
	Key(ImGuiKey_E);
	Key(ImGuiKey_Z);
	ClickOn({1, 4.25f, 2});
	Key(Ctrl | ImGuiKey_E, 2);
	Key(ImGuiKey_E);
	Key(ImGuiKey_Z);
	const double volume = Built();
	const size_t triangles = Tools().Preview()->Bodies[0].Mesh.Content->Triangles.size();
	Undo(60);
	CHECK_FALSE(Tools().IsReady());
	CHECK(Tools().InUse() == ToolId::CubeGrid);
	CHECK(Names().empty());
	Redo(60);
	CHECK_EQ(Built(), volume);
	CHECK_EQ(Tools().Preview()->Bodies[0].Mesh.Content->Triangles.size(), triangles);
	Accept();
	CHECK(Modelling::IsClosed(MeshOf("CubeGrid")));
	CHECK(AreNear(Size("CubeGrid"), {6, 5.25f, 4.75f}));
	CHECK_EQ(StepsDone(), 1);
}

TEST_CASE_FIXTURE(CubeFixture2, "What is half drawn comes back, whatever was done instead")
{
	Press(ImGuiKey_Escape);
	const char* tool = "Modelling/Extrude Polygon";
	bool endsWithTwo = true;
	SUBCASE("polygon") {}
	SUBCASE("path")
	{
		tool = "Modelling/Extrude Path";
	}
	SUBCASE("spline")
	{
		tool = "Modelling/Draw Spline";
	}
	Click(tool);
	ClickOn({-1.5f, 0, -1});
	ClickOn({2.5f, 0, -1});
	REQUIRE(Has("Viewport/Point 2"));

	Click("Modelling/Torus"); // Two points are no polygon, but a path and a line.
	endsWithTwo = Names().size() == 1;
	if (endsWithTwo)
	{
		Undo(2);
		CHECK(Names().empty());
		Press(ImGuiKey_Escape);
		Click(tool);
		ClickOn({-1.5f, 0, -1});
		Click("Modelling/Torus");
		CHECK(Names().empty());
	}
	const char* last = endsWithTwo ? "Viewport/Point 1" : "Viewport/Point 2";
	CHECK_FALSE(Has(last));
	Undo();
	CHECK(Has(last));
	Press(Shift | ImGuiKey_1);
	Rest();
	CHECK_FALSE(Has(last));
	Undo();
	Rest();
	CHECK(Has(last));
	CHECK(Shared().ModeNow() == EditMode::Modelling);
	// Something else is made from the menu: that goes first, then it is there again.
	Click("##shell/create button");
	MoveTo(PlaceOf("Other"));
	Rest();
	Click("Empty");
	Rest();
	CHECK_EQ(Names().size(), 1);
	Undo();
	CHECK(Names().empty());
	CHECK_FALSE(Has(last));
	Undo();
	CHECK(Has(last));
	Redo(); // And on again, with the outline still in hand.
	CHECK_EQ(Names().size(), 1);
	CHECK(Has(last));
}

TEST_CASE_FIXTURE(CubeFixture2, "What is drawn from above, without thickness or beyond all bounds is still something")
{
	Press(ImGuiKey_Escape);
	const auto outline = [&]
	{
		Click("Modelling/Extrude Polygon");
		ClickOn({-1.5f, 0, -1});
		ClickOn({2.5f, 0, -1});
		ClickOn({2.5f, 0, 2});
		ClickOn({-1.5f, 0, 2});
		Press(ImGuiKey_Enter);
	};
	SUBCASE("from above")
	{
		Run("View.Set", R"({"From": [0.5, 20, 0], "At": [0.5, 0, 0], "IsOrthographic": true})");
		Rest();
		outline();
		ClickOn({2, 0, 2.5f});
		Accept();
		if (Tools().InUse() != ToolId::None)
			Accept();
		CHECK(Modelling::IsClosed(MeshOf("Polygon")));
		CHECK(AreNear(Size("Polygon") * vec3(1, 0, 1), {4, 0, 3}));
		CHECK_GT(Size("Polygon").y, 0.1f);
	}
	SUBCASE("without thickness")
	{
		outline();
		ClickOn({2.5f, 1, 2});
		Click("Modelling/New Shape"); // Folded: a button in it has the same name.
		Rest();
		Set("Height", "0");
		Accept();
		CHECK_EQ(MeshOf("Polygon").Triangles.size(), 2);
		CHECK(AreNear(Size("Polygon"), {4, 0, 3}));

		Click("Modelling/Extrude Path");
		ClickOn({-2.5f, 0, -3});
		ClickOn({2.5f, 0, -3});
		Press(ImGuiKey_Enter);
		Set("Height", "0");
		Accept();
		CHECK_EQ(Size("Path").y, 0);
		CHECK_GT(MeshOf("Path").Triangles.size(), 0);
	}
	SUBCASE("beyond all bounds")
	{
		Click("Modelling/Draw Spline");
		ClickOn({-1.5f, 0, -1});
		ClickOn({0.5f, 0, 2});
		ClickOn({2.5f, 0, -1});
		Press(ImGuiKey_Enter);
		Click("Viewport/Point 2");
		OnlyTheGrid();
		Set("Position X", "1e30");
		Accept();
		CHECK_EQ(LinesOf("Spline").Lines.at(0).Knots.size(), 3);
		CHECK(std::isfinite(PlaceOfThing("Spline").Position.x));
	}
}

TEST_CASE_FIXTURE(
	CubeFixture2, "A shape that was worked on, a line and what was made of it go back to nothing and come again")
{
	Press(ImGuiKey_Escape);
	PutBox({0.5f, 0, -0.5f});
	ClickOn({0.5f, 1, -0.5f});
	Key(ImGuiKey_E, 2);
	Accept();
	Click("Modelling/Draw Spline");
	ClickOn({-1.5f, 0, -3});
	ClickOn({2.5f, 0, -3});
	Press(ImGuiKey_Enter);
	Press(ImGuiKey_Enter);
	Click("Modelling/Mesh Splines");
	Press(ImGuiKey_Enter);
	CHECK_EQ(StepsDone(), 4);
	const std::vector<std::string> names = Names();
	const std::string after = Text();
	for (int i = 0; i < 4; i++)
		Run("Edit.Undo");
	Rest();
	CHECK(Names().empty());
	for (int i = 0; i < 4; i++)
		Run("Edit.Redo");
	Rest();
	CHECK(Names() == names);
	CHECK_EQ(Text(), after);
	CHECK_EQ(Volume("Box"), doctest::Approx(3));
}

TEST_SUITE_END();
