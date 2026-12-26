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

	Click("Interface/##outline");
	Rest();
	CHECK_FALSE(Has("Interface/Life"));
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
	CHECK_FALSE(Has("Interface/New Canvas")); // There are some.
	CHECK(Has("Interface/Life"));             // They are still in the list.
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
