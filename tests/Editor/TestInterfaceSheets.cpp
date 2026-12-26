// Whole Canvases on the paper of the Interface page, the folders around them, and the page's own outliner.
#include "Editor/InterfacePageFixture.h"

#include <doctest/doctest.h>

#include <format>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct SheetFixture : PageFixture
{
	std::string Other;

	// "PauseMenu, a menu, layer 20": what it is for, and what goes with it.
	std::string Tell(const std::string& id)
	{
		const Canvas& canvas = Get<Canvas>(id);
		return std::format("{}{}{}, layer {}", ToJson(canvas.Purpose).AsString(), canvas.IsShown ? ", shown" : "",
			canvas.IsMenu ? ", a menu" : "", canvas.Layer);
	}
	void UseFor(const char* purpose)
	{
		Click("Details/##used for");
		Rest();
		Click(purpose);
		Rest();
	}
	SheetFixture() { MakeCanvas(); }
	void MakeOther() { Other = Make(R"({"Kind": "Canvas", "Name": "Other", "Size": [200, 120]})"); }
	vec2 CornerOf(const std::string& id) { return Get<Canvas>(id).Place; }
	void Pick(const std::vector<std::string>& ids)
	{
		Json list = Json::MakeArray();
		for (const std::string& id : ids)
			list.Append(id);
		Editor->Run("Selection.Set", Json::MakeObject({{"Entities", std::move(list)}})).Value();
		Rest();
	}
	void PressAndMove(ImVec2 from, ImVec2 by) // And holds it there.
	{
		MoveTo(from);
		Button(true);
		MoveTo({from.x + by.x / 2, from.y + by.y / 2});
		MoveTo({from.x + by.x, from.y + by.y});
	}
};

} // namespace

TEST_SUITE_BEGIN("InterfaceSheets");

TEST_CASE_FIXTURE(SheetFixture, "A Canvas is moved by its title, and the others stay where they were")
{
	MakeOther();
	const ImVec2 still = PlaceOf("Interface/sheet Canvas"), at = PlaceOf("Interface/sheet Other");
	const std::string before = Text();
	const size_t steps = Steps();
	DragBy("Interface/sheet Other", -40, 60);
	CHECK_EQ(PlaceOf("Interface/sheet Other").x, at.x - 40);
	CHECK_EQ(PlaceOf("Interface/sheet Other").y, at.y + 60);
	CHECK_EQ(PlaceOf("Interface/sheet Canvas").x, still.x);
	CHECK_EQ(PlaceOf("Interface/sheet Canvas").y, still.y);
	CHECK_EQ(Selected(), "Other");
	CHECK_EQ(Steps(), steps + 1);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	CHECK_EQ(Text(), before);

	PressAndMove(PlaceOf("Interface/sheet Other"), {100, 40});
	CHECK_NE(Text(), before);
	Press(ImGuiKey_Escape);
	Button(false);
	Rest();
	CHECK_EQ(Text(), before);
	CHECK_EQ(Steps(), steps);
}

TEST_CASE_FIXTURE(
	SheetFixture, "Canvases that nobody placed yet, as in older files, all get their place with the first drag")
{
	Run("Scene.New", R"({"DiscardChanges": true})");
	for (const char* name : {"A", "B", "C"})
		Run("Entity.Create",
			std::format(R"({{"Name": "{}", "Components": {{"Canvas": {{"Size": [200, 120]}}}}}})", name));
	Rest();
	PlainSize();
	const std::string before = Text(), a = Named("A"), c = Named("C");
	const ImVec2 first = PlaceOf("Interface/sheet A"), last = PlaceOf("Interface/sheet C");
	CHECK(last.x > first.x + 400);
	CHECK_EQ(last.y, first.y);
	const size_t steps = Steps();
	DragBy("Interface/sheet B", 0, 200);
	CHECK_EQ(PlaceOf("Interface/sheet A").x, first.x);
	CHECK_EQ(PlaceOf("Interface/sheet C").x, last.x); // It does not move up.
	CHECK(Get<Canvas>(a).IsPlaced);
	CHECK(Get<Canvas>(c).IsPlaced);
	CHECK_EQ(Steps(), steps + 1);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	CHECK_EQ(Text(), before);
	PressAndMove(PlaceOf("Interface/sheet B"), {40, 40});
	Press(ImGuiKey_Escape);
	Button(false);
	Rest();
	CHECK_EQ(Text(), before);
}

TEST_CASE_FIXTURE(
	SheetFixture, "The ground of a Canvas that is selected moves it, and that of another one draws a frame")
{
	Put("Panel", "A", {20, 20}, {60, 40});
	Drag(At(10, 10), At(100, 100));
	Rest();
	CHECK_EQ(Selected(), "A");
	CHECK_EQ(CornerOf(Top), vec2(0));

	ClickAt(PlaceOf("Interface/sheet Canvas"));
	Rest();
	const ImVec2 at = PlaceOf("Interface/sheet Canvas");
	Drag(At(300, 200), At(330, 210));
	Rest();
	CHECK_EQ(Selected(), "Canvas");
	CHECK_EQ(PlaceOf("Interface/sheet Canvas").x, at.x + 30);
	CHECK_EQ(CornerOf(Top), vec2(30, 10));
	ClickAt(PlaceOf("Interface/box A")); // What lies on it can still be taken.
	CHECK_EQ(Selected(), "A");
}

TEST_CASE_FIXTURE(SheetFixture, "A Canvas is pulled larger at its corners")
{
	Pick({Top});
	const std::string before = Text();
	DragBy("Interface/hold 1 1", 40, -20);
	CHECK_EQ(Get<Canvas>(Top).Size, vec2(520, 250));
	CHECK_EQ(CornerOf(Top), vec2(0, 0));
	DragBy("Interface/hold 0 0.5", 30, 0); // The other side stays.
	CHECK_EQ(Get<Canvas>(Top).Size, vec2(490, 250));
	CHECK_EQ(CornerOf(Top), vec2(30, 0));
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	CHECK_EQ(Text(), before);

	const size_t steps = Steps();
	PressAndMove(PlaceOf("Interface/hold 1 1"), {-600, -600});
	CHECK_EQ(Get<Canvas>(Top).Size, vec2(16, 16));
	Press(ImGuiKey_Escape);
	Button(false);
	Rest();
	CHECK_EQ(Text(), before);
	CHECK_EQ(Steps(), steps);
}

TEST_CASE_FIXTURE(SheetFixture, "Canvases stop in line with each other")
{
	MakeOther();
	Click("Interface/##snap to others");
	Rest();
	const float low = CornerOf(Top).y;
	DragBy("Interface/sheet Other", 7, 40);
	CHECK_EQ(CornerOf(Other).y, low + 40);
	DragBy("Interface/sheet Other", 30, -37); // 3 units below the upper edge of the other one.
	CHECK_EQ(CornerOf(Other).y, low);
	const float left = CornerOf(Other).x;
	Shared().Settings().Interface.SnapCanvas = false;
	DragBy("Interface/sheet Other", 30, 3);
	CHECK_EQ(CornerOf(Other), vec2(left + 30, low + 3));
}

TEST_CASE_FIXTURE(SheetFixture, "On the grid Canvases are drawn, moved and pulled larger in its steps")
{
	Click("Interface/##snap to others");
	Rest();
	Shared().Settings().Interface.SnapGrid = true;
	Shared().Settings().Interface.GridStep = 32;
	Press(ImGuiKey_S);
	Drag(At(510, 20), At(670, 120));
	Rest();
	const std::string drawn = Named("Canvas 2");
	CHECK_EQ(CornerOf(drawn), vec2(512, 32));
	CHECK_EQ(Get<Canvas>(drawn).Size, vec2(160, 96));
	DragBy("Interface/sheet Canvas 2", 50, 40);
	CHECK_EQ(CornerOf(drawn), vec2(576, 64));
	DragBy("Interface/hold 1 1", 20, 20);
	CHECK_EQ(CornerOf(drawn), vec2(576, 64));
	CHECK_EQ(Get<Canvas>(drawn).Size, vec2(192, 128));
}

TEST_CASE_FIXTURE(SheetFixture, "The camera beside the name of a Canvas shows the game behind that one only")
{
	MakeOther();
	Rest();
	const std::string before = Text(), selected = Selected();
	const size_t steps = Steps();
	CHECK_FALSE(Has("Interface/game behind Canvas"));
	CHECK_FALSE(Has("Interface/game behind Other"));
	Click("Interface/##camera Other");
	Rest();
	CHECK(Has("Interface/game behind Other"));
	CHECK_FALSE(Has("Interface/game behind Canvas"));
	Click("Interface/##camera Canvas");
	Rest();
	CHECK(Has("Interface/game behind Other"));
	CHECK(Has("Interface/game behind Canvas"));
	Click("Interface/##camera Other");
	Rest();
	CHECK_FALSE(Has("Interface/game behind Other"));
	CHECK(Has("Interface/game behind Canvas"));
	CHECK_EQ(Selected(), selected); // Nothing below it took the click,
	CHECK_EQ(Text(), before);       // and the scene knows nothing of it.
	CHECK_EQ(Steps(), steps);
}

TEST_CASE_FIXTURE(SheetFixture, "A Canvas that is seen too small has no camera")
{
	MakeOther();
	Zoom("25 %");
	CHECK(Has("Interface/##camera Canvas"));
	CHECK(Has("Interface/sheet Other"));
	CHECK_FALSE(Has("Interface/##camera Other"));
}

TEST_CASE_FIXTURE(SheetFixture, "Copies of a Canvas: beside it with the keys, and where one lets go with Alt")
{
	MakeOther();
	const size_t steps = Steps();
	Pick({Top});
	Click("Interface/canvas"); // The keys belong to the page. That is the ground of the Canvas, which stays selected.
	Pick({Top});
	Press(ImGuiMod_Ctrl | ImGuiKey_D);
	Rest();
	CHECK_EQ(Tree(), "Canvas Canvas 2 Other");
	CHECK_EQ(Steps(), steps + 1);
	const std::string copy = Named("Canvas 2");
	const vec2 corner = CornerOf(copy);
	CHECK(corner.x > CornerOf(Other).x + 200); // Past what stands beside it.
	CHECK_EQ(corner.y, CornerOf(Top).y);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	CHECK_EQ(Tree(), "Canvas Other");

	const std::string before = Text();
	With(ImGuiMod_Alt, [&] { DragBy("Interface/sheet Other", 20, 200); });
	CHECK_EQ(Tree(), "Canvas Other Other 2");
	CHECK_EQ(CornerOf(Named("Other 2")), CornerOf(Other) + vec2(20, 200));
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	CHECK_EQ(Text(), before);
	Hold(ImGuiMod_Alt, true);
	PressAndMove(PlaceOf("Interface/sheet Other"), {20, 100});
	Press(ImGuiKey_Escape);
	Button(false);
	Hold(ImGuiMod_Alt, false);
	Rest();
	CHECK_EQ(Text(), before);
	CHECK_EQ(Selected(), "Other");
}

TEST_CASE_FIXTURE(SheetFixture, "The arrow keys move a Canvas on the paper")
{
	ClickAt(PlaceOf("Interface/sheet Canvas"));
	const size_t steps = Steps();
	Press(ImGuiKey_RightArrow);
	Press(ImGuiMod_Shift | ImGuiKey_DownArrow);
	Rest();
	CHECK_EQ(CornerOf(Top), vec2(1, 10));
	CHECK_EQ(Steps(), steps + 2);
}

TEST_CASE_FIXTURE(
	SheetFixture, "A Canvas lies where it is drawn, and one of a usual size where one clicked if it is free")
{
	const ImVec2 before = PlaceOf("Interface/sheet Canvas");
	Press(ImGuiKey_S);
	Drag(At(510, 20), At(670, 120));
	Rest();
	CHECK_EQ(PlaceOf("Interface/sheet Canvas").x, before.x); // The paper does not jump: one sees it already.
	const std::string drawn = Named("Canvas 2");
	CHECK_EQ(Get<Canvas>(drawn).Size, vec2(160, 100));
	CHECK_EQ(CornerOf(drawn), vec2(510, 20));

	const auto make = [&](ImVec2 at)
	{
		Press(ImGuiKey_S);
		ClickAt(at);
		Rest();
		Click("320 x 180");
		Rest();
	};
	make(At(520, 150));
	CHECK_EQ(CornerOf(Named("Canvas 3")), vec2(520, 150));
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	make(At(-100, 100)); // It would cover the first one.
	CHECK(CornerOf(Named("Canvas 3")).x > 480);
}

TEST_CASE_FIXTURE(SheetFixture, "Drawing around whole Canvases selects those, and not what lies on them")
{
	MakeOther();
	Put("Panel", "A", {20, 20}, {60, 40});
	const ImVec2 from = At(-20, -40), to = At(730, 290);
	Drag(from, to);
	CHECK_EQ(Selected(), "Canvas Other");
	Drag(At(-20, 10), At(100, 100));
	CHECK_EQ(Selected(), "A");
}

TEST_CASE_FIXTURE(SheetFixture, "Canvases are put into a folder, which moves all that is in it")
{
	MakeOther();
	Pick({Top, Other});
	Click("Interface/sheet Canvas");
	Pick({Top, Other});
	const size_t steps = Steps();
	Press(ImGuiMod_Ctrl | ImGuiKey_G);
	Rest();
	CHECK_EQ(Tree(), "Folder(Canvas Other)");
	CHECK_EQ(Steps(), steps + 1);
	Type("Menus"); // It asks for its name.
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_EQ(Tree(), "Menus(Canvas Other)");
	REQUIRE(Has("Interface/folder Menus"));

	const vec2 first = CornerOf(Top), second = CornerOf(Other);
	ClickAt(PlaceOf("Interface/sheet Canvas"));
	CHECK_EQ(Selected(), "Canvas");
	DragBy("Interface/folder Menus", 30, 20);
	CHECK_EQ(Selected(), "Menus");
	CHECK_EQ(CornerOf(Top), first + vec2(30, 20));
	CHECK_EQ(CornerOf(Other), second + vec2(30, 20));

	ClickAt(PlaceOf("Interface/folder Menus"), 1);
	Rest();
	Click("Take Apart");
	Rest();
	CHECK_EQ(Tree(), "Canvas Other");
	CHECK_EQ(CornerOf(Top), first + vec2(30, 20));
	Press(ImGuiMod_Ctrl | ImGuiKey_Z); // One step.
	Rest();
	CHECK_EQ(Tree(), "Menus(Canvas Other)");
}

TEST_CASE_FIXTURE(SheetFixture, "A Canvas goes from folder to folder with its menu, and stays where it lies")
{
	MakeOther();
	Make(R"({"Kind": "Folder", "Name": "Menus"})");
	const ImVec2 at = PlaceOf("Interface/sheet Other");
	const auto choose = [&](const char* folder)
	{
		ClickAt(PlaceOf("Interface/sheet Other"), 1);
		Rest();
		MoveTo(PlaceOf("Folder"));
		for (int i = 0; i < 40; i++) // Until that menu is open. The list at the left has the same names.
			Step();
		Click(folder);
		Rest();
	};
	choose("Menus");
	CHECK_EQ(Tree(), "Canvas Menus(Other)");
	CHECK_EQ(PlaceOf("Interface/sheet Other").x, at.x);
	choose("Out of the Folder");
	CHECK_EQ(Tree(), "Canvas Menus Other");
	CHECK_EQ(PlaceOf("Interface/sheet Other").x, at.x);

	// What is new goes into the folder that is in use.
	Pick({Named("Menus")});
	Click("Interface/##more Canvas");
	Rest();
	Click("640 x 360");
	Rest();
	CHECK_EQ(Tree(), "Canvas Menus(Canvas 2) Other");
}

TEST_CASE_FIXTURE(SheetFixture, "The colours of a folder")
{
	const std::string folder = Make(R"({"Kind": "Folder", "Name": "Menus"})");
	Pick({folder});
	const vec3 before = Get<CanvasFolder>(folder).Color;
	Click("Details/##colour Green");
	Rest();
	const vec3 now = Get<CanvasFolder>(folder).Color;
	CHECK_NE(now, before);
	CHECK(now.g > now.r);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK_EQ(Get<CanvasFolder>(folder).Color, before);
}

TEST_CASE_FIXTURE(SheetFixture, "A folder is taken apart from the Details, and what was in it is selected")
{
	const std::string other = Make(R"({"Kind": "Canvas", "Name": "Other", "Size": [480, 270]})");
	const std::string folder = Make(R"({"Kind": "Folder", "Name": "Menus"})");
	Run("Entity.Reparent", SessionFixture::With(R"({"Entities": [$1, $2], "Parent": $3})", {Top, other, folder}));
	Pick({folder});
	const ImVec2 at = PlaceOf("Interface/sheet Other");
	const size_t steps = Steps();
	Click("Details/Take Apart");
	Rest();
	CHECK_EQ(Tree(), "Canvas Other");
	CHECK_EQ(Selected(), "Canvas Other");
	CHECK_EQ(Steps(), steps + 1);
	CHECK_EQ(PlaceOf("Interface/sheet Other").x, at.x);
}

TEST_CASE_FIXTURE(SheetFixture, "The numbers of a Canvas: where it lies and how large it is")
{
	Pick({Top});
	const auto write = [&](const char* field, const char* number)
	{
		DoubleClick(field);
		Press(ImGuiMod_Ctrl | ImGuiKey_A);
		Type(number);
		Press(ImGuiKey_Enter);
		Rest();
	};
	write("Details/##canvas x", "64");
	write("Details/##canvas height", "300");
	CHECK_EQ(CornerOf(Top), vec2(64, 0));
	CHECK_EQ(Get<Canvas>(Top).Size, vec2(480, 300));

	const std::string before = Text();
	const size_t steps = Steps();
	PressAndMove(PlaceOf("Details/##canvas width"), {40, 0});
	CHECK_NE(Text(), before);
	Press(ImGuiKey_Escape);
	Button(false);
	Rest();
	CHECK_EQ(Text(), before);
	CHECK_EQ(Steps(), steps);
}

// --- what a Canvas is for ---

TEST_CASE_FIXTURE(SheetFixture, "What a Canvas is for is chosen in the Details, and all that goes with it is one step")
{
	MakeOther();
	Pick({Top});
	const std::string before = Text();
	const size_t steps = Steps();
	CHECK_EQ(Tell(Top), "NotSet, shown, layer 0");
	UseFor("Pause Menu");
	CHECK_EQ(Tell(Top), "PauseMenu, a menu, layer 20");
	CHECK_EQ(Steps(), steps + 1);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	CHECK_EQ(Text(), before);

	UseFor("Main Menu");
	CHECK_EQ(Tell(Top), "MainMenu, shown, a menu, layer 30");
	Pick({Other});
	const std::string main = Text();
	UseFor("Start Screen"); // Which comes before the Main Menu.
	CHECK_EQ(Tell(Other), "StartScreen, shown, a menu, layer 40");
	CHECK_EQ(Tell(Top), "MainMenu, a menu, layer 30");
	CHECK_EQ(Steps(), steps + 2);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	CHECK_EQ(Text(), main);
}

TEST_CASE_FIXTURE(SheetFixture, "Only a Canvas for something of one's own asks how it behaves")
{
	const char* rows[] = {"Details/##IsShown", "Details/##IsMenu", "Details/##layer"};
	const auto hasRows = [&](bool areThere)
	{
		for (const char* row : rows)
		{
			CAPTURE(row);
			CHECK_EQ(Has(row), areThere);
		}
	};
	Pick({Top});
	hasRows(false);
	UseFor("Inventory");
	hasRows(false);
	UseFor("Custom");
	hasRows(true);
	CHECK_EQ(Tell(Top), "Custom, a menu, layer 10"); // As it was.
	Click("Details/##IsShown");
	Click("Details/##IsMenu");
	Rest();
	CHECK_EQ(Tell(Top), "Custom, shown, layer 10");
	UseFor("Heads-Up Display");
	hasRows(false);
	CHECK_EQ(Tell(Top), "HeadsUpDisplay, shown, layer 0");
}

TEST_CASE_FIXTURE(SheetFixture, "Several Canvases get the same fill, and are for the same")
{
	MakeOther();
	Pick({Top});
	UseFor("Custom");
	Pick({Top, Other});
	CHECK_FALSE(Has("Details/##IsShown")); // Not all of them have it.
	CHECK_FALSE(Has("Details/##add link"));
	UseFor("Game Over");
	CHECK_EQ(Tell(Top), "GameOver, a menu, layer 30");
	CHECK_EQ(Tell(Other), "GameOver, a menu, layer 30");
	DoubleClick("Details/##fill hex");
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("FFFFFF");
	Press(ImGuiKey_Enter);
	Rest();
	for (const std::string& id : {Top, Other})
		CHECK(glm::all(glm::greaterThan(Get<Canvas>(id).Color, vec4(0.999f))));
}

// --- the outliners ---

TEST_CASE_FIXTURE(SheetFixture, "The page has an outliner of its own, and the other one leaves out what is there")
{
	Put("Panel", "Life", {20, 30}, {100, 60});
	Run("Entity.Create", R"({"Name": "Lamp"})");
	Shared().Show(Ui::PanelId::Outliner);
	Rest();
	CHECK(Has("Interface/Life"));
	CHECK(Has("Interface/Canvas"));
	CHECK_FALSE(Has("Interface/Lamp"));
	CHECK(Has("Outliner/Lamp"));
	CHECK_FALSE(Has("Outliner/Life"));
	CHECK_FALSE(Has("Outliner/Canvas"));

	Click("Interface/Life");
	CHECK_EQ(Selected(), "Life");
	CHECK(Has("Interface/hold 1 1"));

	Shared().Show(Ui::PanelId::Browser);
	Rest();
	CHECK_FALSE(Has("Interface/Life"));
	Click("Outliner/to the interface"); // Where the rest of the scene is.
	Rest();
	CHECK(Has("Interface/Life"));
}

TEST_CASE_FIXTURE(
	SheetFixture, "In the page's outliner the arrows go through the list, and on the paper they move things")
{
	const std::string a = Put("Panel", "A", {20, 30}, {100, 60});
	Put("Panel", "B", {140, 30}, {100, 60});
	Click("Interface/A");
	Press(ImGuiKey_DownArrow);
	Rest();
	CHECK_EQ(Selected(), "B");
	CHECK_EQ(PlaceNow(a), "20 30 100 60");
	Press(ImGuiKey_UpArrow);
	ClickAt(PlaceOf("Interface/box A"));
	Press(ImGuiKey_DownArrow);
	Rest();
	CHECK_EQ(Selected(), "A");
	CHECK_EQ(PlaceNow(a), "20 31 100 60");
}

TEST_CASE_FIXTURE(SheetFixture, "Names are given in the page's outliner, and without it in a field on the page")
{
	Put("Panel", "A", {20, 30}, {100, 60});
	ClickAt(PlaceOf("Interface/box A"));
	Press(ImGuiKey_F2);
	Rest();
	Type("Life");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_EQ(Tree(), "Canvas(Life)");

	while (Has("Interface/Life"))
	{
		Size.x -= 100;
		Rest();
		REQUIRE(Size.x > 400);
	}
	Click("Interface/page view");
	Rest();
	Choose("Frame All");
	ClickAt(PlaceOf("Interface/box Life"));
	Press(ImGuiKey_F2);
	Rest();
	Type("Health");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_EQ(Tree(), "Canvas(Health)");
	ClickAt(PlaceOf("Interface/sheet Canvas"));
	ClickAt(PlaceOf("Interface/sheet Canvas"));
	Rest();
	Type("Menu");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_EQ(Tree(), "Menu(Health)");
}

TEST_CASE_FIXTURE(SheetFixture, "What is hidden in the outliner is not on the paper either")
{
	MakeOther();
	Put("Panel", "Life", {20, 30}, {100, 60});
	const std::string before = Text();
	Editor->Hide(*EntityId::Parse(Other), true);
	Rest();
	CHECK(Has("Interface/sheet Canvas"));
	CHECK_FALSE(Has("Interface/sheet Other"));
	Editor->Hide(*EntityId::Parse(Top), true);
	Rest();
	CHECK_FALSE(Has("Interface/sheet Canvas"));
	CHECK(Has("Interface/note"));
	CHECK(Has("Interface/Life")); // They are still in the list.
	CHECK_EQ(Text(), before);
}

TEST_CASE_FIXTURE(SheetFixture, "In the page's outliner Canvases go into folders, and Boxes do not")
{
	Put("Panel", "Life", {20, 30}, {100, 60});
	Make(R"({"Kind": "Folder", "Name": "Menus"})");
	Drag(PlaceOf("Interface/Life"), PlaceOf("Interface/Menus"));
	Rest();
	CHECK_EQ(Tree(), "Canvas(Life) Menus");
	Drag(PlaceOf("Interface/Canvas"), PlaceOf("Interface/Menus"));
	Rest();
	CHECK_EQ(Tree(), "Menus(Canvas(Life))");
}

TEST_SUITE_END();
