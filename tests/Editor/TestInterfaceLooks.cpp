// How things look, in the Details, and the tools that float over the paper of the Interface page.
#include "Editor/InterfacePageFixture.h"
#include "Editor/Window/GameInterface/InterfaceDetails.h"

#include <doctest/doctest.h>

#include <format>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct LookFixture : PageFixture
{
	LookFixture() { MakeCanvas(); }
	void Pick(const std::string& id)
	{
		Run("Selection.Set", SessionFixture::With(R"({"Entities": [$1]})", {id}));
		Rest();
	}
	void ScrollTo(std::string_view item) // There is more than the panel is high.
	{
		const ImRect above = Item("Details/##search properties").Place;
		const ImVec2 rows(above.Min.x, above.Max.y + 120);
		if (!IsWhole(item))
			Wheel(rows, 100);
		for (int i = 0; i < 60 && !IsWhole(item); i++)
			Wheel(rows, -1);
		REQUIRE_MESSAGE(IsWhole(item), "There is no ", std::string(item), " but ", Book.ListOf("Details"));
	}
	bool IsWhole(std::string_view item) // And not cut off at the edge.
	{
		return Has(item) && Item(item).Place.GetHeight() > Ui::FieldHeight() - 3;
	}
	void ClickIn(std::string_view item)
	{
		ScrollTo(item);
		Click(item);
		Rest();
	}
	void Write(std::string_view field, const char* text)
	{
		ScrollTo(field);
		DoubleClick(field);
		Press(ImGuiMod_Ctrl | ImGuiKey_A);
		Type(text);
		Press(ImGuiKey_Enter);
		Rest();
	}
	bool Near(vec4 a, vec4 b) { return glm::all(glm::lessThan(glm::abs(a - b), vec4(0.004f))); }
};

} // namespace

TEST_SUITE_BEGIN("InterfaceLooks");

TEST_CASE_FIXTURE(LookFixture, "The fill is changed by its number, taken away and given back")
{
	const std::string life = Put("Panel", "Life", {20, 30}, {100, 60});
	Pick(life);
	const size_t steps = Steps();
	Write("Details/##fill hex", "#FF8000");
	CHECK(Near(Get<Picture>(life).Color, vec4(1, 0.2159f, 0, 0.92f))); // As much of it is seen as before.
	CHECK_EQ(Steps(), steps + 1);
	Write("Details/##fill hex", "no colour");
	CHECK_NE(Shared().LastRemark.Text.find("no colour"), std::string::npos);
	CHECK_EQ(Steps(), steps + 1);
	Write("Details/##fill opacity", "50");
	CHECK(Near(Get<Picture>(life).Color, vec4(1, 0.2159f, 0, 0.5f)));

	ClickIn("Details/##remove fill");
	CHECK_FALSE(Get<Picture>(life).IsFilled);
	CHECK_FALSE(Has("Details/##fill hex"));
	ClickIn("Details/##add fill");
	CHECK(Get<Picture>(life).IsFilled);
	CHECK(Near(Get<Picture>(life).Color, vec4(1, 0.2159f, 0, 0.5f)));
}

TEST_CASE_FIXTURE(LookFixture, "The fill of a Canvas is seen once it is given a colour")
{
	Pick(Top);
	const auto now = [&] { return Get<Canvas>(Top).Color; };
	CHECK_EQ(now().a, 0);
	size_t steps = Steps();
	Write("Details/##fill hex", "000000"); // Black is a colour as well.
	CHECK_EQ(now(), vec4(0, 0, 0, 1));
	CHECK_EQ(Steps(), steps + 1);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	steps = Steps();
	Write("Details/##fill hex", "#FF8000");
	CHECK(Near(now(), vec4(1, 0.2159f, 0, 1)));
	CHECK_EQ(Steps(), steps + 1);
	Write("Details/##fill opacity", "50");
	Write("Details/##fill hex", "#0080FF");
	CHECK(Near(now(), vec4(0, 0.2159f, 1, 0.5f))); // As much of it is seen as before.
	Write("Details/##fill opacity", "0");
	CHECK_EQ(now().a, 0);

	const vec4 before = now();
	steps = Steps();
	ClickIn("Details/##fill");
	REQUIRE(Has("##r"));
	Drag(PlaceOf("##r"), {PlaceOf("##r").x + 20, PlaceOf("##r").y});
	Rest();
	CHECK(now().r > before.r);
	CHECK_EQ(now().a, 1);
	CHECK_EQ(Steps(), steps + 1); // The whole drag.
	Press(ImGuiKey_Escape);
	Rest();
	Run("Edit.Undo");
	CHECK_EQ(now(), before);
}

TEST_CASE_FIXTURE(LookFixture, "The colours to choose from stay open until somebody clicks beside them")
{
	const std::string life = Put("Panel", "Life", {20, 30}, {100, 60});
	ClickAt(PlaceOf("Interface/box Life")); // The keys go back to the page when a number is finished.
	Rest();
	ClickIn("Details/##fill");
	const float before = Get<Picture>(life).Color.r;
	for (int i = 0; i < 2; i++)
	{
		REQUIRE(Has("##r"));
		Drag(PlaceOf("##r"), {PlaceOf("##r").x + 20, PlaceOf("##r").y});
		Rest();
	}
	CHECK(Get<Picture>(life).Color.r > before);
	REQUIRE(Has("##r"));
	Press(ImGuiKey_Escape);
	Rest();
	CHECK_FALSE(Has("##r"));
	Press(ImGuiKey_DownArrow); // The keys are the page's again.
	Rest();
	CHECK_EQ(PlaceNow(life), "20 31 100 60");
}

TEST_CASE_FIXTURE(LookFixture, "From one number one goes on to the next with a click")
{
	const std::string life = Put("Panel", "Life", {20, 30}, {100, 60});
	ClickAt(PlaceOf("Interface/box Life"));
	Rest();
	DoubleClick("Details/##x");
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("40");
	DoubleClick("Details/##width"); // Without Enter.
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("120");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_EQ(PlaceNow(life), "40 30 120 60");
	Press(ImGuiKey_DownArrow);
	Rest();
	CHECK_EQ(PlaceNow(life), "40 31 120 60");
}

TEST_CASE_FIXTURE(LookFixture, "What has nothing to see gets a fill, a stroke or an effect of its own")
{
	const std::string box = Put("Box", "Frame", {20, 30}, {100, 60});
	Pick(box);
	const std::string before = Text();
	ClickIn("Details/##add stroke");
	REQUIRE(Editor->Scene().Has<Picture>(Editor->Scene().Find(*EntityId::Parse(box))));
	CHECK_FALSE(Get<Picture>(box).IsFilled);
	CHECK(Get<Picture>(box).Border > 0);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	CHECK_EQ(Text(), before);
	ClickIn("Details/##add fill");
	CHECK(Get<Picture>(box).IsFilled);
	CHECK_EQ(Get<Picture>(box).Border, 0);
}

TEST_CASE_FIXTURE(LookFixture, "The stroke has a colour, a width and a side")
{
	const std::string life = Put("Panel", "Life", {20, 30}, {100, 60});
	Pick(life);
	ClickIn("Details/##add stroke");
	Write("Details/##stroke width", "4");
	Write("Details/##stroke hex", "000000");
	ClickIn("Details/##stroke place");
	Click("Outside");
	Rest();
	const Picture picture = Get<Picture>(life);
	CHECK_EQ(picture.Border, 4);
	CHECK_EQ(picture.BorderColor, vec4(0, 0, 0, 1));
	CHECK_EQ(picture.BorderPlace, PictureBorder::Outside);
	ClickIn("Details/##remove stroke");
	CHECK_EQ(Get<Picture>(life).Border, 0);
	CHECK(Get<Picture>(life).IsFilled);
}

TEST_CASE_FIXTURE(LookFixture, "Shadows and a glow come out of a menu")
{
	const std::string life = Put("Panel", "Life", {20, 30}, {100, 60});
	Pick(life);
	const auto add = [&](const char* name)
	{
		ClickIn("Details/##add effect");
		Click(name);
		Rest();
	};
	const size_t steps = Steps();
	add("Drop Shadow");
	CHECK(Get<Picture>(life).Shadow > 0);
	CHECK(Get<Picture>(life).ShadowOffset.y > 0);
	CHECK_EQ(Steps(), steps + 1);
	Write("Details/##shadow x", "7");
	Write("Details/##shadow blur", "9");
	Write("Details/##shadow spread", "-2");
	CHECK_EQ(Get<Picture>(life).ShadowOffset.x, 7);
	CHECK_EQ(Get<Picture>(life).Shadow, 9);
	CHECK_EQ(Get<Picture>(life).ShadowSpread, -2);
	add("Inner Shadow");
	Write("Details/##inner shadow y", "3");
	Write("Details/##inner blur", "5");
	CHECK_EQ(Get<Picture>(life).InnerShadowOffset.y, 3);
	CHECK_EQ(Get<Picture>(life).InnerShadow, 5);
	CHECK_EQ(Get<Picture>(life).Shadow, 9);
	add("Glow"); // There is one of the two around it.
	CHECK_EQ(Get<Picture>(life).ShadowOffset, vec2(0));
	ClickIn("Details/##remove shadow");
	CHECK_EQ(Get<Picture>(life).Shadow, 0);
	CHECK_EQ(Get<Picture>(life).InnerShadow, 5);
	ClickIn("Details/##remove inner shadow");
	CHECK_EQ(Get<Picture>(life).InnerShadow, 0);
	CHECK(Get<Picture>(life).IsFilled);
}

TEST_CASE_FIXTURE(LookFixture, "Of a text it is the letters that are coloured, and behind it there can be a ground")
{
	Put("Text", "Words", {20, 30}, {200, 40});
	const std::string words = Named("Words");
	Pick(words);
	Write("Details/##fill hex", "ff0000");
	CHECK_EQ(Get<Label>(words).Color, vec4(1, 0, 0, 1));
	ClickIn("Details/##add stroke");
	CHECK(Get<Label>(words).Outline > 0);
	ClickIn("Details/##add effect");
	CHECK_NE(Get<Label>(words).ShadowOffset, vec2(0));
	Write("Details/##text size", "40");
	Write("Details/##line height", "150");
	CHECK_EQ(Get<Label>(words).Size, 40);
	CHECK_EQ(Get<Label>(words).LineHeight, 1.5f);
	CHECK_FALSE(Editor->Scene().Has<Picture>(Editor->Scene().Find(*EntityId::Parse(words))));
	ClickIn("Details/##add fill");
	CHECK(Get<Picture>(words).IsFilled);
	CHECK_EQ(Get<Label>(words).Color, vec4(1, 0, 0, 1));
}

TEST_CASE_FIXTURE(LookFixture, "Esc brings all of the looks back")
{
	const std::string life = Put("Panel", "Life", {20, 30}, {100, 60});
	Pick(life);
	ClickIn("Details/##add effect");
	Click("Drop Shadow");
	Rest();
	const std::string before = Text();
	const size_t steps = Steps();
	for (const char* field : {"Details/##radius", "Details/##opacity", "Details/##shadow blur", "Details/##turn"})
	{
		CAPTURE(field);
		ScrollTo(field);
		const ImVec2 at = PlaceOf(field);
		MoveTo(at);
		Button(true);
		MoveTo({at.x - 10, at.y});
		MoveTo({at.x - 20, at.y});
		CHECK_NE(Text(), before);
		Press(ImGuiKey_Escape);
		Button(false);
		Rest();
		CHECK_EQ(Text(), before);
		CHECK_EQ(Steps(), steps);
	}
}

TEST_CASE_FIXTURE(LookFixture, "The numbers of several that differ are given to all of them")
{
	const std::string a = Put("Panel", "A", {20, 30}, {100, 60}), b = Put("Panel", "B", {140, 30}, {80, 60}),
					  frame = Put("Box", "Frame", {240, 30}, {80, 60});
	Run("Component.Set",
		SessionFixture::With(R"({"Entities": [$1], "Component": "Picture", "Values": {"Radius": 3}})", {b}));
	Run("Selection.Set", SessionFixture::With(R"({"Entities": [$1, $2, $3]})", {a, b, frame}));
	Rest();
	Write("Details/##radius", "9");
	CHECK_EQ(Get<Picture>(a).Radius, 9);
	CHECK_EQ(Get<Picture>(b).Radius, 9);
	CHECK_FALSE(Editor->Scene().Has<Picture>(Editor->Scene().Find(*EntityId::Parse(frame))));
	ClickIn("Details/##add stroke"); // That one as well.
	CHECK(Get<Picture>(frame).Border > 0);
	CHECK_EQ(Get<Picture>(a).Border, Get<Picture>(frame).Border);
}

TEST_CASE_FIXTURE(LookFixture, "A panel becomes a row, and what is in it can be put anywhere again")
{
	const std::string panel = Put("Panel", "Life", {20, 30}, {300, 100});
	Put("Panel", "A", {100, 20}, {40, 40}, panel);
	Pick(panel);
	ClickIn("Details/##add layout");
	REQUIRE(Editor->Scene().Has<Stack>(Editor->Scene().Find(*EntityId::Parse(panel))));
	ClickIn("Details/##direction");
	Click("Row");
	Rest();
	Write("Details/##gap", "12");
	Write("Details/##padding x", "6");
	CHECK_EQ(Get<Stack>(panel).Direction, StackDirection::Row);
	CHECK_EQ(Get<Stack>(panel).Gap, 12);
	CHECK_EQ(Get<Stack>(panel).Padding.x, 6);
	ClickIn("Details/##remove layout");
	CHECK_FALSE(Editor->Scene().Has<Stack>(Editor->Scene().Find(*EntityId::Parse(panel))));
}

TEST_CASE_FIXTURE(LookFixture, "Below the design are only those values that it has not, and a search finds all of them")
{
	const std::string life = Put("Button", "Start", {20, 30}, {100, 60});
	Pick(life);
	CHECK(Has("Details/##turn"));
	for (const char* name : {"Details/Grow", "Details/Pivot", "Details/PressedScale"})
		ScrollTo(name);
	for (const char* name : {"Details/Anchor", "Details/Position", "Details/Opacity", "Details/Radius"})
	{
		CAPTURE(name);
		CHECK_FALSE(Has(name));
	}
	Click("Details/##search properties");
	Type("position");
	Rest();
	CHECK(Has("Details/Position"));
	CHECK_FALSE(Has("Details/##turn")); // Of the design.
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Press(ImGuiKey_Delete);
	Rest();
	CHECK(Has("Details/##turn"));
	Click("Details/##changed only");
	Rest();
	CHECK(Has("Details/Size"));
	CHECK_FALSE(Has("Details/##turn"));
	CHECK_FALSE(Has("Details/Grow"));
}

TEST_CASE_FIXTURE(LookFixture, "What the design has only for something else is listed below it")
{
	Put("Text", "Words", {20, 30}, {200, 40});
	const std::string words = Named("Words");
	Run("Component.Add",
		SessionFixture::With(
			R"({"Entities": [$1, $2], "Component": "Picture", "Fields": {"Border": 3}})", {words, Top}));
	Pick(words); // Its stroke is that of its letters, so the line around its background is not in the design.
	ScrollTo("Details/##add stroke");
	ScrollTo("Details/Border");
	CHECK_FALSE(Has("Details/Radius"));
	Pick(Top);
	ScrollTo("Details/##canvas x");
	ScrollTo("Details/Radius");
	CHECK_FALSE(Has("Details/IsMenu"));
}

TEST_CASE_FIXTURE(LookFixture, "Every field that the design is said to have is one of its component")
{
	size_t components = 0;
	for (const ComponentType* type : Editor->Scene().Registry().All())
	{
		const std::span<const std::string_view> fields = Ui::InterfaceDetails::FieldsOf(type->Name);
		components += !fields.empty();
		for (const std::string_view field : fields)
			CHECK_MESSAGE(type->Description.FindField(field), type->Name, " has no ", std::string(field));
	}
	CHECK_EQ(components, 6);
}

TEST_CASE_FIXTURE(LookFixture, "The design is there without the page as well, but not for what lies in the world")
{
	const std::string life = Put("Panel", "Life", {20, 30}, {100, 60});
	Shared().Show(Ui::PanelId::Browser);
	Rest();
	Pick(life);
	Write("Details/##x", "48");
	CHECK_EQ(PlaceNow(life), "48 30 100 60");
	CHECK(Has("Details/##turn"));
	CHECK_FALSE(Has("Interface/canvas")); // It does not come to the front for that.
	const std::string lamp =
		Run("Entity.Create", R"({"Name": "Lamp", "Components": {"PointLight": {}}})").Find("Entity")->AsString();
	Pick(lamp);
	CHECK_FALSE(Has("Details/##turn"));
	Run("Selection.Set", SessionFixture::With(R"({"Entities": [$1, $2]})", {life, lamp}));
	Rest();
	CHECK_FALSE(Has("Details/##turn"));
}

TEST_CASE_FIXTURE(LookFixture, "Words, how many are in a line, and the layer are written there too")
{
	Put("Text", "Words", {20, 30}, {200, 40});
	const std::string words = Named("Words"), row = Put("Row", "Slots", {20, 100}, {300, 60});
	Pick(words);
	Write("Details/##text", "Game over");
	CHECK_EQ(Get<Label>(words).Text, "Game over");
	ClickIn("Details/##even digits");
	CHECK(Get<Label>(words).HasEvenDigits);
	Pick(row);
	Write("Details/##per line", "4");
	CHECK_EQ(Get<Stack>(row).PerLine, 4);
	Pick(Top);
	ClickIn("Details/##used for"); // Of any other Canvas what it is for says that.
	Click("Custom");
	Rest();
	Write("Details/##layer", "2");
	CHECK_EQ(Get<Canvas>(Top).Layer, 2);
}

TEST_CASE_FIXTURE(LookFixture, "What stands in a row holds on to nothing, so there are no anchors for it")
{
	Put("Row", "Slots", {20, 100}, {300, 60});
	const std::string row = Named("Slots"), slot = Put("Panel", "Slot", {0, 0}, {40, 40}, row);
	Pick(row);
	CHECK(Has("Details/BottomRight"));
	Pick(slot);
	CHECK_FALSE(Has("Details/BottomRight"));
	CHECK_FALSE(Item("Details/##x").IsEnabled);
	CHECK(Item("Details/##width").IsEnabled);
}

TEST_CASE_FIXTURE(LookFixture, "Each press of the anchors and of what puts things in line is a step of its own")
{
	const std::string life = Put("Panel", "Life", {20, 30}, {100, 60});
	Pick(life);
	const size_t steps = Steps();
	ClickIn("Details/##align Left");
	ClickIn("Details/##align Top");
	Click("Details/BottomRight");
	Click("Details/Middle");
	Rest();
	CHECK_EQ(Steps(), steps + 4);
	CHECK_EQ(PlaceNow(life), "0 0 100 60");
}

// --- the bar ---

TEST_CASE_FIXTURE(LookFixture, "Tools that are alike share a button, which shows the one that was used last")
{
	CHECK(Has("Interface/##tool Panel"));
	CHECK_FALSE(Has("Interface/##tool Picture"));
	Click("Interface/##more Panel");
	Rest();
	Click("Picture");
	Rest();
	CHECK(Has("Interface/##tool Picture"));
	CHECK_FALSE(Has("Interface/##tool Panel"));
	Drag(At(20, 30), At(120, 90));
	Rest();
	CHECK_EQ(Tree(), "Canvas(Picture)");
	CHECK(Has("Interface/##tool Picture"));
	Click("Interface/##more Row");
	Rest();
	Click("Column");
	Rest();
	CHECK(Has("Interface/##tool Column"));
	Press(ImGuiKey_R); // The key of the Panel brings that back.
	CHECK(Has("Interface/##tool Panel"));
	Press(ImGuiKey_Escape);
}

TEST_CASE_FIXTURE(LookFixture, "The Button is one of the tools that share theirs with the Panel")
{
	CHECK_FALSE(Has("Interface/##tool Button"));
	Press(ImGuiKey_B);
	CHECK(Has("Interface/##tool Button"));
	CHECK_FALSE(Has("Interface/##tool Panel"));
	Press(ImGuiKey_R);
	CHECK(Has("Interface/##tool Panel"));
	CHECK_FALSE(Has("Interface/##tool Button"));
	Press(ImGuiKey_Escape);
	Rest();

	Click("Interface/##more Panel");
	Rest();
	for (const char* name : {"Panel", "Picture", "Button", "Bar", "Box"})
	{
		CAPTURE(name);
		CHECK(IsInMenu(name));
	}
	Choose("Button");
	Drag(At(20, 30), At(140, 70));
	Rest();
	CHECK_EQ(Tree(), "Canvas(Button(Label))");
}

TEST_CASE_FIXTURE(LookFixture, "The bar lies in the lower middle of the paper, and framing keeps clear of it")
{
	const ImRect paper = Item("Interface/canvas").Place, select = Item("Interface/##tool Select").Place,
				 last = Item("Interface/##more snap").Place;
	CHECK((select.Min.x + last.Max.x) / 2 == doctest::Approx((paper.Min.x + paper.Max.x) / 2).epsilon(0.02));
	CHECK(select.Max.y < paper.Max.y);
	CHECK(select.Min.y > paper.Max.y - 80);
	Click("Interface/sheet Canvas");
	Press(ImGuiKey_F);
	Rest();
	CHECK(PlaceOf("Interface/hold 1 1").y < select.Min.y);
	CHECK(PlaceOf("Interface/sheet Canvas").y > paper.Min.y);
}

TEST_CASE_FIXTURE(LookFixture, "The list at the left is there as long as the page has room for it")
{
	Put("Panel", "Life", {20, 30}, {100, 60});
	REQUIRE(Has("Interface/Life"));
	const float before = Size.x, wide = Item("Interface/canvas").Place.GetWidth();
	float last = wide;
	while (Has("Interface/Life"))
	{
		last = Item("Interface/canvas").Place.GetWidth();
		Size.x -= 100;
		Rest();
		REQUIRE(Size.x > 400);
	}
	CHECK(Item("Interface/canvas").Place.GetWidth() > last); // The paper has its room.
	CHECK(Has("Interface/##more snap"));                     // And all tools are still there.
	Size.x = before;
	Rest();
	CHECK(Has("Interface/Life"));
	CHECK_EQ(Item("Interface/canvas").Place.GetWidth(), wide);
}

TEST_SUITE_END();
