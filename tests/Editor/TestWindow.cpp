// The editor's window as somebody uses it with a mouse and a keyboard. Nothing is drawn: that is in tests/Render.
#include "Editor/WindowFixture.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Interface/InterfaceComponents.h"
#include "Engine/Render/Components.h"

#include <doctest/doctest.h>

#include <algorithm>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct UseFixture : WindowFixture
{
	std::string SelectedNames() const
	{
		std::string names;
		for (const EntityId id : Editor->Selected())
			names += (names.empty() ? "" : " ") + Editor->Shown().NameOf(Editor->Shown().Find(id));
		return names;
	}
	static bool IsQuestionOpen() { return ImGui::GetTopMostPopupModal() != nullptr; }
	Entity Named(std::string_view name) const
	{
		for (const World::OutlineEntry& entry : Editor->Shown().Outline())
			if (Editor->Shown().NameOf(entry.At) == name)
				return entry.At;
		FAIL("there is no ", std::string(name));
		return Entity::None;
	}
	vec3 PositionOf(std::string_view name) const { return Editor->Shown().TryGet<Transform>(Named(name))->Position; }
	void Clear(std::string_view field) // Of what is in it, with the cursor in it.
	{
		Click(field);
		Press(ImGuiMod_Ctrl | ImGuiKey_A);
	}
};

} // namespace

TEST_SUITE_BEGIN("Window");

TEST_CASE_FIXTURE(SessionFixture, "The projects menu waits until the panels have their places")
{
	for (const bool isFirstTime : {true, false})
	{
		CAPTURE(isFirstTime); // Then the panels have to find their places first.
		Ui::Interface interface;
		const Ui::ItemBook& book = interface.NameItems();
		Ui::Shell shell(*Editor);
		shell.Shared().Frame.HasCard = false;
		shell.ShowProjects();
		for (int i = 0; i < 20; i++)
		{
			ImGui::GetIO().DisplaySize = {1600, 900};
			ImGui::GetIO().DeltaTime = 1.0f / 60;
			interface.Begin(1);
			shell.Draw();
			interface.End();
			interface.SkipDrawing();
		}
		CHECK(book.Find("projects menu/Create project"));
		shell.KeepLayout();
		REQUIRE_FALSE(Editor->UserPreferences().Layout.empty());
	}
}

TEST_CASE("Names in the code are written as people read them")
{
	CHECK(Ui::WordsOf("CastsShadows") == "Casts Shadows");
	CHECK(Ui::WordsOf("IsOrthographic") == "Orthographic");
	CHECK(Ui::WordsOf("Island") == "Island");
	CHECK(Ui::WordsOf("UVRect") == "UV Rect");
	CHECK(Ui::WordsOf("GroundColor") == "Ground Colour");
	CHECK(Ui::WordsOf("") == "");
}

// --- projects, scenes and saving ---

TEST_CASE_FIXTURE(UseFixture, "A project is made by typing its name")
{
	Shared().Actions.Run(Ui::ActionId::NewProject);
	Rest();
	Clear("projects menu/##Location");
	Type(PathToUtf8(Folder / "Games").c_str());
	Clear("projects menu/##Name");
	Type("Tower: 2");
	CHECK_FALSE(Has("projects menu/Create project")); // No folder can be called that.
	Clear("projects menu/##Name");
	Type("Tower");
	Click("projects menu/2D scene");
	Click("projects menu/Create project");
	Rest();
	CHECK_FALSE(IsQuestionOpen());
	REQUIRE(Editor->Project());
	CHECK(Editor->Project()->Name == "Tower");
	CHECK(std::filesystem::equivalent(Editor->ProjectFolder(), Folder / "Games/Tower"));
	CHECK(Tree().starts_with("Camera"));
	REQUIRE(Shared().Known());
	CHECK(Shared().Known()->Name == "Tower");

	// The name can be typed at once, and what goes wrong is said where it was asked.
	Shared().Actions.Run(Ui::ActionId::NewProject);
	Rest();
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("Tower");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK(IsQuestionOpen());
	Press(ImGuiKey_Escape);
	Rest();
	CHECK_FALSE(IsQuestionOpen());
}

TEST_CASE_FIXTURE(UseFixture, "A folder without a project leads to the projects menu, ready to make one")
{
	MakeProject();
	Shared().Dialogs.AskForFolder = [&](const std::string&) { return Folder / "Nothing"; };
	Shared().Actions.Run(Ui::ActionId::OpenProject);
	Rest();
	REQUIRE(IsQuestionOpen());
	Click("projects menu/2D scene");
	CHECK(Has("projects menu/Create project"));
}

TEST_CASE_FIXTURE(UseFixture, "A scene is asked for its name when it is saved for the first time")
{
	MakeProject();
	Create("Crate");
	Press(ImGuiMod_Ctrl | ImGuiKey_S);
	Rest();
	REQUIRE(Has("save as/Save"));
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("Levels/First");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_FALSE(IsQuestionOpen());
	CHECK_FALSE(Editor->IsModified());
	CHECK(std::filesystem::exists(Folder / "Courtyard/Levels/First.scene"));
	CHECK(Shared().Known()->LastScene == "Levels/First.scene");
	// From now on it has one.
	Create("Lid");
	Press(ImGuiMod_Ctrl | ImGuiKey_S);
	Rest();
	CHECK_FALSE(IsQuestionOpen());
	CHECK_FALSE(Editor->IsModified());

	// Another one by the same name is not replaced unasked.
	Run("Scene.New");
	Press(ImGuiMod_Ctrl | ImGuiKey_S);
	Rest();
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("Levels/First");
	CHECK(Has("save as/Replace"));
	Press(ImGuiKey_Escape);
	Rest();
	CHECK_FALSE(IsQuestionOpen());
	CHECK(Editor->ScenePath().empty());
}

TEST_CASE_FIXTURE(UseFixture, "What is not saved is not lost without a question")
{
	MakeProject();
	Run("Scene.Save", R"({"Path": "First.scene"})");
	const auto begin = [&]
	{
		Create("Crate");
		Press(ImGuiMod_Ctrl | ImGuiKey_N);
		Rest();
		REQUIRE(Has("Don't Save"));
	};
	begin();
	Press(ImGuiKey_Escape); // The careful answer.
	Rest();
	CHECK_FALSE(IsQuestionOpen());
	CHECK(Tree() == "Crate");

	begin();
	Click("Don't Save");
	Rest();
	CHECK(Tree().empty());
	Run("Scene.Open", R"({"Path": "First.scene"})");
	CHECK(Tree().empty());

	begin();
	Press(ImGuiKey_Enter); // Saves, and goes on.
	Rest();
	CHECK(Tree().empty());
	CHECK(Editor->ScenePath().empty());
	Run("Scene.Open", R"({"Path": "First.scene"})");
	CHECK(Tree() == "Crate");

	// Nothing to lose, no question.
	Press(ImGuiMod_Ctrl | ImGuiKey_N);
	Rest();
	CHECK_FALSE(IsQuestionOpen());
	CHECK(Editor->ScenePath().empty());

	Create("Crate");
	Shared().Frame.WasAskedToClose = true;
	Rest();
	CHECK_FALSE(Window->HasEnded());
	Click("Don't Save");
	Rest();
	CHECK(Window->HasEnded());
}

TEST_CASE_FIXTURE(UseFixture, "Esc closes a menu, and nothing else")
{
	const std::string crate = Create("Crate");
	Run("Selection.Set", With(R"({"Entities": [$1]})", {crate}));
	Rest();
	Click("File");
	REQUIRE(Has("Save As..."));
	Press(ImGuiKey_Escape);
	Rest();
	CHECK_FALSE(Has("Save As..."));
	CHECK(SelectedNames() == "Crate");
	Click("Viewport/view");
	Rest();
	REQUIRE(Has("Frame All"));
	Press(ImGuiKey_Escape);
	Rest();
	CHECK_FALSE(Has("Frame All"));
	CHECK(SelectedNames() == "Crate");
}

// --- the Outliner ---

TEST_CASE_FIXTURE(UseFixture, "The Outliner selects, hides, renames, sorts and hangs one thing on another")
{
	for (const char* name : {"Wall", "Crate", "Lamp"})
		Create(name);
	Rest();
	Click("Outliner/Wall");
	CHECK(SelectedNames() == "Wall");
	Hold(ImGuiMod_Ctrl, true);
	Click("Outliner/Lamp");
	CHECK(SelectedNames() == "Wall Lamp");
	Click("Outliner/Wall");
	Hold(ImGuiMod_Ctrl, false);
	CHECK(SelectedNames() == "Lamp");
	Click("Outliner/Lamp"); // From here on.
	Hold(ImGuiMod_Shift, true);
	Click("Outliner/Wall");
	Hold(ImGuiMod_Shift, false);
	CHECK(SelectedNames() == "Lamp Crate Wall");

	Click("Outliner/Eye of Crate"); // It is one of those that are selected, so they go with it.
	CHECK(Editor->Hidden().size() == 3);
	CHECK(SelectedNames() == "Lamp Crate Wall");
	CHECK(Editor->GetHistory().Steps().size() == 3); // It is no part of the scene.
	Click("Outliner/Eye of Crate");
	CHECK(Editor->Hidden().empty());

	Click("Outliner/Crate");
	Press(ImGuiKey_F2);
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("Box");
	Press(ImGuiKey_Escape);
	Rest();
	CHECK(Tree() == "Wall Crate Lamp");
	Press(ImGuiKey_F2);
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("Box");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK(Tree() == "Wall Box Lamp");

	Drag(PlaceOf("Outliner/Lamp"), PlaceOf("Outliner/Wall"));
	Rest();
	CHECK(Tree() == "Wall(Lamp) Box");
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK(Tree() == "Wall Box Lamp");

	Click("Outliner/Name"); // Only what is seen is sorted.
	Rest();
	CHECK(PlaceOf("Outliner/Box").y < PlaceOf("Outliner/Lamp").y);
	CHECK(PlaceOf("Outliner/Lamp").y < PlaceOf("Outliner/Wall").y);
	CHECK(Tree() == "Wall Box Lamp");

	Click("Outliner/##search scene");
	Type("wa");
	Rest();
	CHECK(Has("Outliner/Wall"));
	CHECK_FALSE(Has("Outliner/Box"));
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Press(ImGuiKey_Backspace);
	Rest();
	CHECK(Has("Outliner/Box"));

	Click("Outliner/Box");
	Press(ImGuiKey_Delete);
	Rest();
	CHECK(Tree() == "Wall Lamp");
}

// --- Details ---

TEST_CASE_FIXTURE(UseFixture, "The Outliner does not stay scrolled to where nothing is any more")
{
	for (int i = 0; i < 60; i++)
		Create("Thing " + std::to_string(i));
	const std::string last = Create("Last");
	Editor->Select({*EntityId::Parse(last)});
	Rest();
	REQUIRE(Has("Outliner/Last"));
	REQUIRE_FALSE(Has("Outliner/Thing 0"));
	Run("Scene.New", R"({"DiscardChanges": true})");
	Create("Only");
	Rest();
	CHECK(Has("Outliner/Only"));
}

TEST_CASE_FIXTURE(UseFixture, "The menu deletes and brings back while the Outliner shows it")
{
	MakeProject();
	Create("Crate");
	Create("Lamp");
	Rest();
	Click("Outliner/Crate");
	Click("Edit");
	Click("Delete");
	CHECK(Tree() == "Lamp");
	CHECK_FALSE(Has("Outliner/Crate"));
	Click("Edit");
	Click("Undo"); // Brings back what is selected again.
	CHECK(Has("Outliner/Crate"));
}

TEST_CASE_FIXTURE(UseFixture, "A number is typed, dragged and set back, each as one step")
{
	const std::string crate = Create("Crate");
	Run("Selection.Set", With(R"({"Entities": [$1]})", {crate}));
	Rest();
	const auto field = [&](size_t which) // The three of the position, the rotation and the scale.
	{
		std::vector<ImVec2> places;
		for (const Ui::ItemBook::Item& item : Book.Items())
			if (item.Window == "Details" && (item.Label == "##x" || item.Label == "##y" || item.Label == "##z"))
				places.push_back(item.Place.GetCenter());
		REQUIRE(places.size() > which);
		return places[which];
	};
	const size_t before = Editor->GetHistory().Steps().size();
	ClickAt(field(1));
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("2.5");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK(PositionOf("Crate") == vec3(0, 2.5f, 0));
	CHECK(Editor->GetHistory().Steps().size() == before + 1);

	ClickAt(field(1));
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("9");
	Press(ImGuiKey_Escape);
	Rest();
	CHECK(PositionOf("Crate") == vec3(0, 2.5f, 0));
	CHECK(Editor->GetHistory().Steps().size() == before + 1);
	CHECK(SelectedNames() == "Crate");

	const ImVec2 x = field(0);
	Drag(x, {x.x + 60, x.y});
	Rest();
	CHECK(PositionOf("Crate").x > 0);
	CHECK(Editor->GetHistory().Steps().size() == before + 2);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK(PositionOf("Crate") == vec3(0, 2.5f, 0));
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK(PositionOf("Crate") == vec3(0));
}

TEST_CASE_FIXTURE(UseFixture, "What several things have in common is changed in all of them")
{
	const std::string a = Create("A"), b = Create("B");
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "Transform", "Values": {"Position": [1, 2, 3]}})", {b}));
	Run("Selection.Set", With(R"({"Entities": [$1, $2]})", {a, b}));
	Rest();
	std::vector<ImVec2> places;
	for (const Ui::ItemBook::Item& item : Book.Items())
		if (item.Window == "Details" && item.Label == "##z")
			places.push_back(item.Place.GetCenter());
	REQUIRE(places.size() == 3);
	ClickAt(places[0]);
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("7");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK(PositionOf("A") == vec3(0, 0, 7));
	CHECK(PositionOf("B") == vec3(1, 2, 7));
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK(PositionOf("A") == vec3(0));
	CHECK(PositionOf("B") == vec3(1, 2, 3));
}

TEST_CASE_FIXTURE(UseFixture, "A component is added by its name")
{
	const std::string lamp = Create("Lamp");
	Run("Selection.Set", With(R"({"Entities": [$1]})", {lamp}));
	Rest();
	Click("Details/Add");
	Rest();
	Type("point");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK(Editor->Scene().TryGet<PointLight>(Named("Lamp")));
	CHECK(Has("Details/Point Light"));
}

// --- the viewport ---

TEST_CASE_FIXTURE(UseFixture, "The viewport selects what is clicked and pulls it by its arrows")
{
	MakeProject();
	Run("Entity.Create",
		WriteJson(Json::MakeObject({{"Name", "Crate"},
			{"Components", Json::MakeObject({{"Transform", Json::MakeObject()},
							   {"MeshRenderer", Json::MakeObject({{"Mesh", BuiltInMesh("Cube").ToText()}})}})}})));
	Run("View.Set", R"({"From": [0, 0, 6], "At": [0, 0, 0]})");
	Run("Selection.Set", R"({"Entities": []})");
	Rest();
	const ImVec2 middle = PlaceOf("Viewport/picture");
	ClickAt(middle);
	CHECK(SelectedNames() == "Crate");
	ClickAt({middle.x - 300, middle.y - 120}); // Beside it.
	CHECK(SelectedNames().empty());
	Hold(ImGuiMod_Ctrl, true);
	ClickAt(middle);
	Hold(ImGuiMod_Ctrl, false);
	CHECK(SelectedNames() == "Crate");

	Press(ImGuiKey_W);
	Rest();
	CHECK(Shared().Settings().Tool == GizmoTool::Move);
	const size_t before = Editor->GetHistory().Steps().size();
	const ImVec2 arrow = PlaceOf("Viewport/Move X");
	Drag(arrow, {arrow.x + 80, arrow.y});
	Rest();
	const vec3 there = PositionOf("Crate");
	CHECK(there.x > 0.2f);
	CHECK(there.y == 0);
	CHECK(there.z == 0);
	CHECK(Editor->GetHistory().Steps().size() == before + 1);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK(PositionOf("Crate") == vec3(0));

	// Esc while it is held puts it back.
	const ImVec2 again = PlaceOf("Viewport/Move X");
	MoveTo(again);
	Button(true);
	MoveTo({again.x + 40, again.y});
	MoveTo({again.x + 80, again.y});
	CHECK(PositionOf("Crate").x > 0.2f);
	Press(ImGuiKey_Escape);
	Button(false);
	Rest();
	CHECK(PositionOf("Crate") == vec3(0));
	CHECK(SelectedNames() == "Crate");
}

TEST_CASE_FIXTURE(UseFixture, "What the selected camera sees is shown in a corner of the viewport")
{
	MakeProject();
	const auto put = [&](const char* values) { return Run("Entity.Create", values).Find("Entity")->AsString(); };
	const std::string crate = put(R"({"Name": "Crate", "Components": {"Transform": {}}})"),
					  eye = put(R"({"Name": "Eye", "Components": {"Transform": {}, "Camera": {}}})");
	const auto select = [&](const std::string& entities)
	{
		Run("Selection.Set", R"({"Entities": [)" + entities + "]}");
		Rest();
	};
	const std::string quotedCrate = '"' + crate + '"', quotedEye = '"' + eye + '"';
	const char* preview = "Viewport/camera preview";
	select(quotedCrate);
	CHECK(!Has(preview));
	select(quotedEye);
	REQUIRE(Has(preview));
	const ImRect picture = Item("Viewport/picture").Place, small = Item(preview).Place;
	CHECK(picture.Contains(small));
	CHECK(small.GetWidth() < picture.GetWidth() * 0.3f);
	CHECK(small.GetHeight() < picture.GetHeight() / 2);

	// It lies on the scene: a click on it does not reach what is behind, which would select nothing.
	ClickAt(small.GetCenter());
	CHECK(SelectedNames() == "Eye");
	select(quotedEye + ", " + quotedCrate);
	CHECK(Has(preview));

	Shared().Settings().Overlays.CameraPreview = false;
	Rest();
	CHECK(!Has(preview));
	Shared().Settings().Overlays.CameraPreview = true;
	Rest();
	CHECK(Has(preview));

	// The viewport itself shows what the camera sees while the game is played in it.
	Shared().Played = PlayMode::Viewport;
	Run("Play.Start");
	Rest();
	CHECK(!Has(preview));
	Run("Play.Stop");
	Rest();
	CHECK(Has(preview));
	Run("Entity.Delete", R"({"Entities": [)" + quotedEye + "]}");
	Rest();
	CHECK(!Has(preview));
}

TEST_CASE_FIXTURE(UseFixture, "The picture of what the selected camera sees has the size and the shape one pulls it to")
{
	MakeProject();
	const Json made = Run("Entity.Create", R"({"Name": "Eye", "Components": {"Transform": {}, "Camera": {}}})");
	Run("Selection.Set", WriteJson(Json::MakeObject({{"Entities", Json::MakeArray({*made.Find("Entity")})}})));
	Rest();
	const char *preview = "Viewport/camera preview", *corner = "Viewport/camera preview corner",
			   *right = "Viewport/camera preview right edge", *upper = "Viewport/camera preview upper edge";
	const ViewportOverlays& chosen = Shared().Settings().Overlays;
	const ImRect picture = Item("Viewport/picture").Place, usual = Item(preview).Place;
	const size_t steps = Editor->GetHistory().Steps().size();
	const vec3 stood = Editor->View().Position;
	const auto check = [&](float width, float height) // Its lower left corner stays.
	{
		const ImRect place = Item(preview).Place;
		CHECK(place.Min.x == usual.Min.x);
		CHECK(place.Max.y == usual.Max.y);
		CHECK(std::abs(place.GetWidth() - width) <= 1);
		CHECK(std::abs(place.GetHeight() - height) <= 1);
	};
	const auto pull = [&](const char* hold, ImVec2 way)
	{
		const ImVec2 at = PlaceOf(hold);
		Drag(at, {at.x + way.x, at.y + way.y});
	};

	// Until then it has the shape of most screens, whatever that of the viewport is, and the same share of any
	// viewport.
	const ImVec2 began = Size;
	for (const ImVec2 other : {ImVec2(2560, 1440), ImVec2(3840, 2160), ImVec2(2560, 900), ImVec2(1200, 1400), began})
	{
		Size = other;
		Rest();
		const ImRect place = Item(preview).Place, all = Item("Viewport/picture").Place;
		CHECK(place.GetWidth() / place.GetHeight() == doctest::Approx(16.0f / 9).epsilon(0.01));
		const float across = place.GetWidth() / all.GetWidth(), up = place.GetHeight() / all.GetHeight();
		CHECK(std::max(across / 0.28f, up / 0.4f) == doctest::Approx(1).epsilon(0.01));
	}

	// Each edge moves alone, and the corner takes both along.
	float width = usual.GetWidth(), height = usual.GetHeight();
	MoveTo(PlaceOf(right));
	CHECK(ImGui::GetMouseCursor() == ImGuiMouseCursor_ResizeEW);
	pull(right, {90, 25});
	check(width += 90, height);
	MoveTo(PlaceOf(upper));
	CHECK(ImGui::GetMouseCursor() == ImGuiMouseCursor_ResizeNS);
	pull(upper, {40, -20});
	check(width, height += 20);
	MoveTo(PlaceOf(corner));
	CHECK(ImGui::GetMouseCursor() == ImGuiMouseCursor_ResizeNESW);
	pull(corner, {-70, -10});
	check(width -= 70, height += 10);

	// With Shift the corner keeps the shape.
	Hold(ImGuiMod_Shift, true);
	pull(corner, {width * 0.2f, -height * 0.2f});
	Hold(ImGuiMod_Shift, false);
	check(width *= 1.2f, height *= 1.2f);

	// It is kept from one day to the next, and in a viewport of another size.
	REQUIRE(SavePreferences(Folder / "Editor.json", Shared().Settings()).IsOk());
	const ViewportOverlays read = LoadPreferences(Folder / "Editor.json").Overlays;
	CHECK(read.CameraPreviewWidth == chosen.CameraPreviewWidth);
	CHECK(read.CameraPreviewShape == chosen.CameraPreviewShape);
	const ImVec2 size = Size;
	for (const ImVec2 other : {ImVec2(size.x - 200, size.y), ImVec2(size.x, size.y - 150)})
	{
		Size = other;
		Rest();
		const ImRect place = Item(preview).Place;
		CHECK(place.GetWidth() / place.GetHeight() == doctest::Approx(width / height).epsilon(0.01));
		CHECK(place.Min.y > Item("Viewport/Scale").Place.Max.y);
	}
	Size = size;
	Rest();
	check(width, height);

	// Never over the tools, and never so small that nothing is seen.
	Drag(PlaceOf(corner), {picture.Max.x - 5, picture.Min.y + 5});
	const ImRect largest = Item(preview).Place;
	CHECK(largest.GetWidth() == doctest::Approx(picture.GetWidth() * 0.7f).epsilon(0.01));
	CHECK(largest.GetHeight() > height);
	CHECK(largest.Min.y > Item("Viewport/Scale").Place.Max.y);
	Hold(ImGuiMod_Shift, true);
	pull(corner, {-300, 0}); // As far as the shape allows, not further.
	Hold(ImGuiMod_Shift, false);
	const ImRect smaller = Item(preview).Place;
	CHECK(smaller.GetWidth() < largest.GetWidth());
	CHECK(smaller.GetWidth() / smaller.GetHeight() ==
		  doctest::Approx(largest.GetWidth() / largest.GetHeight()).epsilon(0.02));
	Drag(PlaceOf(corner), {usual.Min.x, usual.Max.y});
	check(140, 60);

	const ViewportOverlays before = chosen;
	ClickAt(PlaceOf(corner)); // Without a way it was no pull.
	CHECK(chosen.CameraPreviewWidth == before.CameraPreviewWidth);
	CHECK(chosen.CameraPreviewShape == before.CameraPreviewShape);
	DoubleClick(preview);
	CHECK(chosen.CameraPreviewWidth == 0);
	CHECK(chosen.CameraPreviewShape == 0);
	check(usual.GetWidth(), usual.GetHeight());
	ClickAt(PlaceOf(corner));
	CHECK(chosen.CameraPreviewWidth == 0);

	// All of that was about the window, not about the scene.
	CHECK(SelectedNames() == "Eye");
	CHECK(Editor->GetHistory().Steps().size() == steps);
	CHECK(Editor->View().Position == stood);
}

TEST_CASE("The picture of what the selected camera sees can be drawn, and its size kept, in every shape")
{
	const char *preview = "Viewport/camera preview", *corner = "Viewport/camera preview corner";
	const auto show = [](WindowFixture& window)
	{
		window.MakeProject();
		const Json made =
			window.Run("Entity.Create", R"({"Name": "Eye", "Components": {"Transform": {}, "Camera": {}}})");
		window.Run(
			"Selection.Set", WriteJson(Json::MakeObject({{"Entities", Json::MakeArray({*made.Find("Entity")})}})));
		window.Rest();
	};
	const auto isKept = [](WindowFixture& window)
	{
		const ViewportOverlays& chosen = window.Shared().Settings().Overlays;
		REQUIRE(SavePreferences(window.Folder / "Editor.json", window.Shared().Settings()).IsOk());
		const ViewportOverlays read = LoadPreferences(window.Folder / "Editor.json").Overlays;
		return read.CameraPreviewWidth == chosen.CameraPreviewWidth &&
			   read.CameraPreviewShape == chosen.CameraPreviewShape;
	};
	SUBCASE("that the settings take")
	{
		for (const float scale : {1.0f, 0.5f})
		{
			WindowFixture window(false, {1600, 900}, scale);
			show(window);
			for (const vec2 chosen : {vec2(0, 0.001f), vec2(0.01f, 100)})
			{
				window.Shared().Settings().Overlays.CameraPreviewWidth = chosen.x;
				window.Shared().Settings().Overlays.CameraPreviewShape = chosen.y;
				window.Rest();
				const ImRect place = window.Item(preview).Place; // Nothing to draw into would be an error of the card.
				CHECK(place.GetWidth() >= 139 * scale);
				CHECK(place.GetHeight() >= 59 * scale);
				CHECK(window.Item("Viewport/picture").Place.Contains(place));
			}
		}
	}
	SUBCASE("that it is pulled to with Shift, out to its largest width")
	{
		WindowFixture window(false, {2560, 1300});
		show(window);
		ViewportOverlays& chosen = window.Shared().Settings().Overlays;
		const float room = window.Item("Viewport/picture").Place.GetWidth();
		size_t lost = 0;
		for (int width = 600; width < 660; width++)
		{
			chosen.CameraPreviewWidth = (static_cast<float>(width) + 0.5f) / room;
			chosen.CameraPreviewShape = static_cast<float>(width) / 150;
			window.Rest();
			const ImVec2 at = window.PlaceOf(corner);
			window.Hold(ImGuiMod_Shift, true);
			window.Drag(at, {at.x + 1500, at.y - 500});
			window.Hold(ImGuiMod_Shift, false);
			REQUIRE(chosen.CameraPreviewWidth == doctest::Approx(0.7f).epsilon(0.001));
			lost += !isKept(window);
		}
		CHECK(lost == 0);
	}
	SUBCASE("that it is pulled to in a very large window")
	{
		WindowFixture window(false, {7680, 2160}, 0.5f);
		show(window);
		const ImVec2 at = window.PlaceOf(corner);
		window.Drag(at, {window.Size.x - 10, window.Item(preview).Place.Max.y - 2});
		CHECK(window.Item(preview).Place.GetWidth() > 99 * window.Item(preview).Place.GetHeight());
		CHECK(isKept(window));
	}
}

TEST_CASE_FIXTURE(UseFixture, "The right button looks around, and with it the keys fly")
{
	Run("View.Set", R"({"From": [0, 1, 6], "At": [0, 1, 0]})");
	Rest();
	const ImVec2 middle = PlaceOf("Viewport/picture");
	const vec3 before = Editor->View().Position;
	const float was = Editor->View().Yaw;
	MoveTo(middle);
	Button(true, 1);
	MoveTo({middle.x + 40, middle.y});
	Step();
	CHECK(Shared().Frame.WantsPointer);
	CHECK(Shared().IsFlying);
	CHECK(Editor->View().Yaw != was);
	const GizmoTool tool = Shared().Settings().Tool;
	Hold(ImGuiKey_W, true);
	for (int i = 0; i < 30; i++)
		Step();
	Hold(ImGuiKey_W, false);
	CHECK(glm::distance(Editor->View().Position, before) > 1);
	CHECK(Shared().Settings().Tool == tool); // Now W does not mean the tool.
	const float speed = Shared().Settings().FlightSpeed;
	ImGui::GetIO().AddMouseWheelEvent(0, 1);
	Step();
	Step();
	CHECK(Shared().Settings().FlightSpeed > speed);
	Button(false, 1);
	Step();
	CHECK_FALSE(Shared().Frame.WantsPointer);
	CHECK_FALSE(Shared().IsFlying);
	CHECK(Editor->GetHistory().Steps().empty());
}

TEST_CASE_FIXTURE(UseFixture, "What the mouse did before a button went down does not move the view")
{
	Run("View.Set", R"({"From": [0, 1, 6], "At": [0, 1, 0]})");
	Rest();
	const ImVec2 middle = PlaceOf("Viewport/picture");
	for (const int button : {1, 2, 0})
	{
		CAPTURE(button);
		if (button == 0)
			ImGui::GetIO().AddKeyEvent(ImGuiMod_Alt, true);
		MoveTo({middle.x - 200, middle.y - 100});
		Step();
		const ViewCamera before = Editor->View();
		// A quick hand and a slow picture: both are new in the same one.
		ImGui::GetIO().AddMousePosEvent(middle.x, middle.y);
		Button(true, button);
		CHECK(Shared().Frame.WantsPointer);
		CHECK(Editor->View().Position == before.Position);
		CHECK(Editor->View().Yaw == before.Yaw);
		CHECK(Editor->View().Pitch == before.Pitch);
		MoveTo({middle.x + 40, middle.y});
		CHECK((Editor->View().Position != before.Position || Editor->View().Yaw != before.Yaw));
		Button(false, button);
		Step();
	}
	ImGui::GetIO().AddKeyEvent(ImGuiMod_Alt, false);
	Step();
}

TEST_CASE_FIXTURE(UseFixture, "The gizmo in the corner turns the view")
{
	Rest();
	Click("Look Top");
	for (int i = 0; i < 60; i++) // It turns there, and does not jump.
		Step();
	CHECK(Editor->View().Ahead().y < -0.999f);
}

// --- the game ---

TEST_CASE_FIXTURE(UseFixture, "The game has the keys until Esc, and Esc again ends it")
{
	MakeProject();
	Create("Player");
	Run("Project.Set",
		R"({"Values": {"Input": {"Actions": [{"Name": "Move", "Kind": "Vector", "Bindings": [{"Control": "D"}]}]}}})");
	Rest();
	Press(ImGuiMod_Alt | ImGuiKey_P);
	Rest();
	REQUIRE(Shared().IsPlaying());
	CHECK(Shared().HasGameInput);
	CHECK(Window->IsAwake());
	CHECK_FALSE(Item("##shell/Save").IsEnabled);
	const std::vector<InputEvent> keys = {{InputControl::D, 1}};
	Window->SendToGame(keys, vec2(1));
	Editor->Advance(0.5);
	CHECK(PositionOf("Player").x > 0.5f);
	const GizmoTool tool = Shared().Settings().Tool;
	Press(ImGuiKey_W);
	CHECK(Shared().Settings().Tool == tool);

	Press(ImGuiKey_Escape);
	CHECK(Shared().IsPlaying());
	CHECK_FALSE(Shared().HasGameInput);
	Press(ImGuiKey_Escape);
	Rest();
	CHECK_FALSE(Shared().IsPlaying());
	CHECK(PositionOf("Player") == vec3(0));
}

TEST_CASE_FIXTURE(UseFixture, "Esc closes a menu that a button has opened before it gives back the keys")
{
	MakeProject();
	const auto make = [&](const std::string& arguments)
	{ return Run("Interface.Create", arguments).Find("Entity")->AsString(); };
	const std::string menu = make(R"({"Kind": "Canvas", "Name": "Main"})"),
					  options = make(R"({"Kind": "Canvas", "Name": "Options"})"),
					  button = make(std::format(R"({{"Kind": "Button", "Parent": "{}"}})", menu));
	Run("Interface.Link", std::format(R"({{"From": "{}", "To": "{}", "By": "{}"}})", menu, options, button));
	Rest();
	Press(ImGuiMod_Alt | ImGuiKey_P);
	Rest();
	REQUIRE(Shared().HasGameInput);
	Run("Play.Click", std::format(R"({{"Entity": "{}"}})", button));
	Editor->Advance(0.1);
	const auto isShown = [&](const std::string& id)
	{ return Editor->Shown().TryGet<Canvas>(Editor->Shown().Find(*EntityId::Parse(id)))->IsShown; };
	CHECK(isShown(options));
	CHECK_FALSE(isShown(menu));
	const std::vector<InputEvent> key = {{InputControl::Escape, 1}, {InputControl::Escape, 0}};
	Window->SendToGame(key, vec2(1));
	Editor->Advance(0.1); // As in the program: the game has taken its step when the window hears of the key.
	Press(ImGuiKey_Escape);
	CHECK(Shared().HasGameInput);
	CHECK(isShown(menu));
	CHECK_FALSE(isShown(options));
	Press(ImGuiKey_Escape);
	CHECK_FALSE(Shared().HasGameInput);
}

TEST_CASE_FIXTURE(UseFixture, "Esc is for the game's Pause Menu, where the pointer is free for it and for Stop")
{
	MakeProject();
	Run("Project.Set",
		R"({"Values": {"Input": {"Actions": [{"Name": "Look", "Kind": "Vector", "Bindings": [{"Control": "MouseX"}]}]}}})");
	const std::string menu =
		Run("Interface.Create", R"({"Kind": "Canvas", "Name": "Pause"})").Find("Entity")->AsString();
	Run("Interface.Use", std::format(R"({{"Canvases": ["{}"], "For": "PauseMenu"}})", menu));
	Rest();
	Press(ImGuiMod_Alt | ImGuiKey_P);
	Rest();
	REQUIRE(Shared().HasGameInput);
	CHECK(Shared().Frame.WantsPointer);
	const std::vector<InputEvent> key = {{InputControl::Escape, 1}, {InputControl::Escape, 0}};
	const auto escape = [&]
	{
		Window->SendToGame(key, vec2(1));
		Press(ImGuiKey_Escape);
		Editor->Advance(0.1);
		Rest();
	};
	for (const bool isOpen : {true, false, true})
	{
		escape();
		CHECK(Shared().HasGameInput);
		CHECK(Editor->Game()->Interface().IsPaused() == isOpen);
		CHECK(Shared().Frame.WantsPointer != isOpen);
	}
	Run("Play.Pause"); // By the editor: nothing reaches the game's menu now.
	Rest();
	Press(ImGuiKey_Escape);
	CHECK_FALSE(Shared().HasGameInput);
	Press(ImGuiKey_Escape);
	Rest();
	CHECK_FALSE(Shared().IsPlaying());
}

TEST_CASE_FIXTURE(UseFixture, "A game that turns with the mouse holds the pointer, another one shows it")
{
	MakeProject();
	Rest();
	Press(ImGuiMod_Alt | ImGuiKey_P);
	Rest();
	CHECK(Shared().HasGameInput);
	CHECK_FALSE(Shared().Frame.WantsPointer);
	Press(ImGuiMod_Alt | ImGuiKey_P);
	Rest();
	REQUIRE_FALSE(Shared().IsPlaying());
	Run("Project.Set",
		R"({"Values": {"Input": {"Actions": [{"Name": "Look", "Kind": "Vector", "Bindings": [{"Control": "MouseX"}]}]}}})");
	Press(ImGuiMod_Alt | ImGuiKey_P);
	Rest();
	CHECK(Shared().Frame.WantsPointer);
	Press(ImGuiKey_Escape);
	Rest();
	CHECK_FALSE(Shared().Frame.WantsPointer);
}

// --- the Content Browser ---

struct BrowserFixture : UseFixture
{
	BrowserFixture()
	{
		MakeProject();
		Editor->SetTrash(
			[this](const std::filesystem::path& path) -> Result<void>
			{
				Thrown.push_back(PathToUtf8(path.filename()));
				std::filesystem::remove_all(path);
				return {};
			});
		Run("Asset.Create", R"({"Path": "Materials/Red.material"})");
		Run("Asset.Create", R"({"Path": "Materials/Blue.material"})");
		Rest();
	}
	bool IsThere(const char* path) const { return std::filesystem::exists(Folder / "Courtyard" / path); }

	std::vector<std::string> Thrown;
};

TEST_CASE_FIXTURE(BrowserFixture, "Files are found, renamed, copied and thrown away in the Content Browser")
{
	DoubleClick("Content Browser/Materials");
	Rest();
	REQUIRE(Has("Content Browser/Red"));
	Click("Content Browser/Red");
	CHECK(Shared().SelectedAssets.size() == 1);
	Press(ImGuiKey_F2);
	Rest();
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("Rust");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK(IsThere("Materials/Rust.material"));
	CHECK_FALSE(IsThere("Materials/Red.material"));

	Click("Content Browser/Rust");
	Press(ImGuiMod_Ctrl | ImGuiKey_D);
	Rest();
	size_t count = 0;
	for (const auto& entry : std::filesystem::directory_iterator(Folder / "Courtyard/Materials"))
		count += entry.path().extension() == ".material";
	CHECK(count == 3);
	Press(ImGuiKey_Escape);
	Rest();

	Click("Content Browser/Blue");
	Press(ImGuiKey_Delete);
	Rest();
	REQUIRE(IsQuestionOpen());
	Press(ImGuiKey_Escape);
	Rest();
	CHECK(IsThere("Materials/Blue.material"));
	Click("Content Browser/Blue");
	Press(ImGuiKey_Delete);
	Rest();
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_FALSE(IsThere("Materials/Blue.material"));
	REQUIRE_FALSE(Thrown.empty());
	CHECK(Thrown[0] == "Blue.material");
	CHECK_FALSE(Has("Content Browser/Blue"));

	Press(ImGuiKey_Backspace); // Up.
	Rest();
	CHECK(Has("Content Browser/Materials"));
	Click("Content Browser/##search files");
	Type("rus");
	Rest();
	CHECK(Has("Content Browser/Rust")); // Also in the folders below.
}

TEST_CASE_FIXTURE(BrowserFixture, "What is selected in the Content Browser is shown and changed in Details")
{
	DoubleClick("Content Browser/Materials");
	Rest();
	Click("Content Browser/Red");
	Rest();
	CHECK(Shared().IsAssetInDetails);
	const ImVec2 name = PlaceOf("Details/IsUnlit");
	const auto box = std::ranges::find_if(Book.Items(), [&](const Ui::ItemBook::Item& item)
		{ return item.Label == "##value" && std::abs(item.Place.GetCenter().y - name.y) < 6; });
	REQUIRE(box != Book.Items().end());
	ClickAt(box->Place.GetCenter());
	Rest();
	const AssetId id = Shared().SelectedAssets.at(0);
	const Json read = Run("Asset.Read", With(R"({"Assets": [$1]})", {id.ToText()}));
	CHECK(WriteJson(read).find("\"IsUnlit\": true") != std::string::npos);
	CHECK(Editor->GetHistory().Steps().size() == 1);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK(Editor->GetHistory().Position() == 0);
}

// --- the log and the history ---

TEST_CASE_FIXTURE(UseFixture, "The history goes back to where one clicks, and says what each step was about")
{
	Create("Wall");
	const std::string crate = Create("Crate");
	Create("Lid", crate);
	Run("Entity.Delete", With(R"({"Entities": [$1]})", {crate}));
	const auto& steps = Editor->GetHistory().Steps();
	REQUIRE(steps.size() == 4);
	CHECK(steps[0].About == "Wall");
	CHECK(steps[2].About == "Lid");
	CHECK(steps[3].About == "Crate and 1 more");
	ClickTab("History");
	Rest();
	Click("History/As it was opened");
	Rest();
	CHECK(Tree().empty());
	CHECK(Editor->GetHistory().Position() == 0);
	const Ui::ItemBook::Item last = Item("History/" + steps[3].Label);
	ClickAt(last.Place.GetCenter());
	Rest();
	CHECK(Editor->GetHistory().Position() == 4);
	CHECK(Tree() == "Wall");
}

TEST_CASE("A mistake in how the window is put together goes to the log, once, and never over what somebody does")
{
	Ui::Interface interface;
	interface.MakeCurrent();
	ImGui::GetIO().DisplaySize = {400, 300};
	ImGui::GetIO().ConfigErrorRecoveryEnableAssert = false; // Where a debugger could be this stops the program.
	const uint64_t before = Log::LastNumber();
	for (int i = 0; i < 5; i++)
	{
		ImGui::GetIO().DeltaTime = 1.0f / 60;
		interface.Begin(1);
		ImGui::Begin("Broken");
		ImGui::SetCursorPosY(500);
		ImGui::End();
		interface.End();
		CHECK_FALSE(ImGui::FindWindowByName("##Tooltip_Error"));
	}
	const std::vector<LogEntry> said = Log::ReadAfter(before);
	REQUIRE_EQ(said.size(), 1);
	CHECK_EQ(said[0].Level, LogLevel::Warning);
	CHECK_NE(said[0].Message.find("'Broken'"), std::string::npos);

	// Two things that look the same to Dear ImGui.
	for (int i = 0; i < 5; i++)
	{
		ImGui::GetIO().DeltaTime = 1.0f / 60;
		ImGui::GetIO().AddMousePosEvent(20, 40);
		interface.Begin(1);
		ImGui::SetNextWindowPos({0, 0});
		ImGui::Begin("Doubled");
		ImGui::Button("Same##1", {200, 60});
		ImGui::SameLine();
		ImGui::Button("Same##1", {200, 60});
		ImGui::End();
		interface.End();
	}
	CHECK_EQ(Log::ReadAfter(said[0].Number).size(), 1);
	CHECK_EQ(interface.Mistakes().size(), 2);
}

TEST_CASE_FIXTURE(UseFixture, "What goes wrong is said, and stands in the Output Log")
{
	CHECK_FALSE(Shared().Run("Scene.Open", *ReadJson(R"({"Path": "Nowhere.scene"})")));
	CHECK(Shared().LastRemark.Level >= LogLevel::Warning);
	CHECK(Shared().LastRemark.Text.find("Nowhere") != std::string::npos);
	ClickTab("Output Log");
	Rest();
	Click("Output Log/Messages");
	Click("Output Log/Errors");
	Click("Output Log/##copy log");
	CHECK(Clipboard.find("Nowhere") != std::string::npos);
	CHECK(Clipboard.find("Info") == std::string::npos);
}

TEST_SUITE_END();
