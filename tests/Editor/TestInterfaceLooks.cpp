// How things look, at the side of the Interface page, and the tools that float over its paper.
#include "Editor/InterfacePageFixture.h"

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
	void ScrollTo(std::string_view item) // The side is longer than the page is high.
	{
		const ImRect paper = Item("Interface/canvas").Place;
		const ImVec2 side(paper.Max.x + 100, paper.Max.y - 20);
		if (!IsWhole(item))
			Wheel(side, 100);
		for (int i = 0; i < 40 && !IsWhole(item); i++)
			Wheel(side, -1);
		REQUIRE_MESSAGE(IsWhole(item), "There is no ", std::string(item), " but ", Book.ListOf("Interface"));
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
	Write("Interface/##fill hex", "#FF8000");
	CHECK(Near(Get<Picture>(life).Color, vec4(1, 0.2159f, 0, 0.92f))); // As much of it is seen as before.
	CHECK_EQ(Steps(), steps + 1);
	Write("Interface/##fill hex", "no colour");
	CHECK_NE(Shared().LastRemark.Text.find("no colour"), std::string::npos);
	CHECK_EQ(Steps(), steps + 1);
	Write("Interface/##fill opacity", "50");
	CHECK(Near(Get<Picture>(life).Color, vec4(1, 0.2159f, 0, 0.5f)));

	ClickIn("Interface/##remove fill");
	CHECK_FALSE(Get<Picture>(life).IsFilled);
	CHECK_FALSE(Has("Interface/##fill hex"));
	ClickIn("Interface/##add fill");
	CHECK(Get<Picture>(life).IsFilled);
	CHECK(Near(Get<Picture>(life).Color, vec4(1, 0.2159f, 0, 0.5f)));
}

TEST_CASE_FIXTURE(LookFixture, "What has nothing to see gets a fill, a stroke or an effect of its own")
{
	const std::string box = Put("Box", "Frame", {20, 30}, {100, 60});
	Pick(box);
	const std::string before = Text();
	ClickIn("Interface/##add stroke");
	REQUIRE(Editor->Scene().Has<Picture>(Editor->Scene().Find(*EntityId::Parse(box))));
	CHECK_FALSE(Get<Picture>(box).IsFilled);
	CHECK(Get<Picture>(box).Border > 0);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	CHECK_EQ(Text(), before);
	ClickIn("Interface/##add fill");
	CHECK(Get<Picture>(box).IsFilled);
	CHECK_EQ(Get<Picture>(box).Border, 0);
}

TEST_CASE_FIXTURE(LookFixture, "The stroke has a colour, a width and a side")
{
	const std::string life = Put("Panel", "Life", {20, 30}, {100, 60});
	Pick(life);
	ClickIn("Interface/##add stroke");
	Write("Interface/##stroke width", "4");
	Write("Interface/##stroke hex", "000000");
	ClickIn("Interface/##stroke place");
	Click("Outside");
	Rest();
	const Picture picture = Get<Picture>(life);
	CHECK_EQ(picture.Border, 4);
	CHECK_EQ(picture.BorderColor, vec4(0, 0, 0, 1));
	CHECK_EQ(picture.BorderPlace, PictureBorder::Outside);
	ClickIn("Interface/##remove stroke");
	CHECK_EQ(Get<Picture>(life).Border, 0);
	CHECK(Get<Picture>(life).IsFilled);
}

TEST_CASE_FIXTURE(LookFixture, "Shadows and a glow come out of a menu")
{
	const std::string life = Put("Panel", "Life", {20, 30}, {100, 60});
	Pick(life);
	const auto add = [&](const char* name)
	{
		ClickIn("Interface/##add effect");
		Click(name);
		Rest();
	};
	const size_t steps = Steps();
	add("Drop Shadow");
	CHECK(Get<Picture>(life).Shadow > 0);
	CHECK(Get<Picture>(life).ShadowOffset.y > 0);
	CHECK_EQ(Steps(), steps + 1);
	Write("Interface/##shadow x", "7");
	Write("Interface/##shadow blur", "9");
	Write("Interface/##shadow spread", "-2");
	CHECK_EQ(Get<Picture>(life).ShadowOffset.x, 7);
	CHECK_EQ(Get<Picture>(life).Shadow, 9);
	CHECK_EQ(Get<Picture>(life).ShadowSpread, -2);
	add("Inner Shadow");
	Write("Interface/##inner shadow y", "3");
	Write("Interface/##inner blur", "5");
	CHECK_EQ(Get<Picture>(life).InnerShadowOffset.y, 3);
	CHECK_EQ(Get<Picture>(life).InnerShadow, 5);
	CHECK_EQ(Get<Picture>(life).Shadow, 9);
	add("Glow"); // There is one of the two around it.
	CHECK_EQ(Get<Picture>(life).ShadowOffset, vec2(0));
	ClickIn("Interface/##remove shadow");
	CHECK_EQ(Get<Picture>(life).Shadow, 0);
	CHECK_EQ(Get<Picture>(life).InnerShadow, 5);
	ClickIn("Interface/##remove inner shadow");
	CHECK_EQ(Get<Picture>(life).InnerShadow, 0);
	CHECK(Get<Picture>(life).IsFilled);
}

TEST_CASE_FIXTURE(LookFixture, "Of a text it is the letters that are coloured, and behind it there can be a ground")
{
	Put("Text", "Words", {20, 30}, {200, 40});
	const std::string words = Named("Words");
	Pick(words);
	Write("Interface/##fill hex", "ff0000");
	CHECK_EQ(Get<Label>(words).Color, vec4(1, 0, 0, 1));
	ClickIn("Interface/##add stroke");
	CHECK(Get<Label>(words).Outline > 0);
	ClickIn("Interface/##add effect");
	CHECK_NE(Get<Label>(words).ShadowOffset, vec2(0));
	Write("Interface/##text size", "40");
	Write("Interface/##line height", "150");
	CHECK_EQ(Get<Label>(words).Size, 40);
	CHECK_EQ(Get<Label>(words).LineHeight, 1.5f);
	CHECK_FALSE(Editor->Scene().Has<Picture>(Editor->Scene().Find(*EntityId::Parse(words))));
	ClickIn("Interface/##add fill");
	CHECK(Get<Picture>(words).IsFilled);
	CHECK_EQ(Get<Label>(words).Color, vec4(1, 0, 0, 1));
}

TEST_CASE_FIXTURE(LookFixture, "Esc brings all of the looks back")
{
	const std::string life = Put("Panel", "Life", {20, 30}, {100, 60});
	Pick(life);
	ClickIn("Interface/##add effect");
	Click("Drop Shadow");
	Rest();
	const std::string before = Text();
	const size_t steps = Steps();
	for (const char* field :
		{"Interface/##radius", "Interface/##opacity", "Interface/##shadow blur", "Interface/##turn"})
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
	Write("Interface/##radius", "9");
	CHECK_EQ(Get<Picture>(a).Radius, 9);
	CHECK_EQ(Get<Picture>(b).Radius, 9);
	CHECK_FALSE(Editor->Scene().Has<Picture>(Editor->Scene().Find(*EntityId::Parse(frame))));
	ClickIn("Interface/##add stroke"); // That one as well.
	CHECK(Get<Picture>(frame).Border > 0);
	CHECK_EQ(Get<Picture>(a).Border, Get<Picture>(frame).Border);
}

TEST_CASE_FIXTURE(LookFixture, "A panel becomes a row, and what is in it can be put anywhere again")
{
	const std::string panel = Put("Panel", "Life", {20, 30}, {300, 100});
	Put("Panel", "A", {100, 20}, {40, 40}, panel);
	Pick(panel);
	ClickIn("Interface/##add layout");
	REQUIRE(Editor->Scene().Has<Stack>(Editor->Scene().Find(*EntityId::Parse(panel))));
	ClickIn("Interface/##direction");
	Click("Row");
	Rest();
	Write("Interface/##gap", "12");
	Write("Interface/##padding x", "6");
	CHECK_EQ(Get<Stack>(panel).Direction, StackDirection::Row);
	CHECK_EQ(Get<Stack>(panel).Gap, 12);
	CHECK_EQ(Get<Stack>(panel).Padding.x, 6);
	ClickIn("Interface/##remove layout");
	CHECK_FALSE(Editor->Scene().Has<Stack>(Editor->Scene().Find(*EntityId::Parse(panel))));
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

TEST_CASE_FIXTURE(LookFixture, "The bar lies in the lower middle of the paper, and framing keeps clear of it")
{
	const ImRect paper = Item("Interface/canvas").Place, select = Item("Interface/##tool Select").Place,
				 last = Item("Interface/##numbers").Place;
	CHECK((select.Min.x + last.Max.x) / 2 == doctest::Approx((paper.Min.x + paper.Max.x) / 2).epsilon(0.02));
	CHECK(select.Max.y < paper.Max.y);
	CHECK(select.Min.y > paper.Max.y - 80);
	Click("Interface/sheet Canvas");
	Press(ImGuiKey_F);
	Rest();
	CHECK(PlaceOf("Interface/hold 1 1").y < select.Min.y);
	CHECK(PlaceOf("Interface/sheet Canvas").y > paper.Min.y);
}

TEST_CASE_FIXTURE(LookFixture, "The switches in the bar take the list and the side away")
{
	const float wide = Item("Interface/canvas").Place.GetWidth();
	Click("Interface/##outline");
	Rest();
	const float wider = Item("Interface/canvas").Place.GetWidth();
	CHECK(wider > wide + 100);
	Click("Interface/##numbers");
	Rest();
	CHECK(Item("Interface/canvas").Place.GetWidth() > wider + 100);
	Click("Interface/##outline");
	Click("Interface/##numbers");
	Rest();
	CHECK_EQ(Item("Interface/canvas").Place.GetWidth(), wide);
}

TEST_SUITE_END();
