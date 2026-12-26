// The arrows of the Interface page, from what a player clicks to the Canvas that this opens.
#include "Editor/GameInterface/BoxTools.h"
#include "Editor/GameInterface/CanvasLinks.h"
#include "Editor/InterfacePageFixture.h"

#include <doctest/doctest.h>

#include <format>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct LinkFixture : PageFixture // Two Canvases beside each other, and on the first one two buttons and a text.
{
	std::string Options, Play, More, Title;

	LinkFixture()
	{
		MakeCanvas();
		Options = Make(R"({"Kind": "Canvas", "Name": "Options", "Size": [200, 120], "Low": [700, 40]})");
		Play = Put("Button", "Play", {40, 60}, {120, 40});
		More = Put("Button", "More", {40, 160}, {120, 40});
		Title = Put("Panel", "Title", {240, 20}, {120, 40});
		Run("Selection.Set", R"({"Entities": []})");
		Rest();
	}
	std::vector<CanvasLink> Links(const std::string& canvas) { return Get<Canvas>(canvas).Links; }
	std::vector<CanvasLink> Links() { return Links(Top); }
	void Link(const std::string& by = {})
	{
		Run("Interface.Link", std::format(R"({{"From": "{}", "To": "{}"{}}})", Top, Options,
								  by.empty() ? "" : std::format(R"(, "By": "{}")", by)));
		Rest();
	}
	void Pick(const std::string& id)
	{
		Run("Selection.Set", std::format(R"({{"Entities": ["{}"]}})", id));
		Rest();
	}
	std::string By(size_t index = 0) { return Editor->Scene().NameOf(Editor->Scene().Find(Links().at(index).By)); }
	void DragHandleTo(ImVec2 at)
	{
		Drag(PlaceOf("Interface/link handle"), at);
		Rest();
	}
	ImVec2 OnOptions() { return At(40, 40, "Interface/sheet Options"); }
};

constexpr const char* s_Arrow = "Interface/arrow Canvas Options";

} // namespace

TEST_SUITE_BEGIN("InterfaceLinks");

TEST_CASE_FIXTURE(LinkFixture, "A click on an arrow asks what opens the Canvas that it leads to")
{
	CHECK_FALSE(Has(s_Arrow));
	Link();
	REQUIRE(Has(s_Arrow));
	const size_t steps = Steps();
	Click(s_Arrow);
	Rest();
	Click("Play");
	Rest();
	CHECK_EQ(By(), "Play");
	CHECK_EQ(Steps(), steps + 1);

	Click(s_Arrow); // It begins at the button now.
	Rest();
	Click("More");
	Rest();
	CHECK_EQ(By(), "More");
	Click(s_Arrow);
	Rest();
	Click("On Top of It");
	Rest();
	CHECK_EQ(Links()[0].Opens, CanvasOpening::OnTop);
	CHECK_EQ(Links().size(), 1);
	CHECK_EQ(Steps(), steps + 3);
}

TEST_CASE_FIXTURE(LinkFixture, "Anything on the Canvas can be what opens the other one, and becomes a button by it")
{
	Link();
	Click(s_Arrow);
	Rest();
	Click("Something Else");
	Rest();
	Click("Title");
	Rest();
	CHECK_EQ(By(), "Title");
	CHECK(Editor->Scene().Has<Engine::Button>(Editor->Scene().Find(*EntityId::Parse(Title))));
}

TEST_CASE_FIXTURE(LinkFixture, "What opens it can be picked on the Canvas, unless one thinks better of it")
{
	Link();
	const std::string before = Text();
	const auto begin = [&]
	{
		Click(s_Arrow);
		Rest();
		Click("Pick It on the Canvas");
		Rest();
	};
	begin();
	Press(ImGuiKey_Escape);
	Rest();
	ClickAt(At(100, 80));
	Rest();
	CHECK_EQ(Text(), before);
	CHECK_EQ(Selected(), "Play"); // A click is only a click again.

	begin();
	ClickAt(OnOptions()); // Nothing there can open it.
	Rest();
	CHECK_EQ(Text(), before);

	begin();
	ClickAt(At(100, 80));
	Rest();
	CHECK_EQ(By(), "Play");
	CHECK_EQ(Selected(), "");
}

TEST_CASE_FIXTURE(LinkFixture, "Whoever takes a tool does not pick what opens it any more")
{
	Link();
	Click(s_Arrow);
	Rest();
	Click("Pick It on the Canvas");
	Rest();
	Press(ImGuiKey_R);
	Rest();
	const size_t things = Editor->Scene().Outline().size();
	ClickAt(At(100, 80)); // On the button Play.
	Rest();
	CHECK_FALSE(Links()[0].By);
	CHECK_EQ(Editor->Scene().Outline().size(), things + 1);
}

TEST_CASE_FIXTURE(LinkFixture, "An arrow under the mouse says what it does")
{
	Link(Play);
	MoveTo(PlaceOf(s_Arrow));
	Rest();
	const std::string tag =
		"Interface/tag " + WordsOn(Editor->Scene(), Editor->Scene().Find(*EntityId::Parse(Play))) + " opens Options";
	CHECK(Has(tag));
	Run("Interface.Unlink", std::format(R"({{"From": "{}", "Index": 0}})", Top));
	Rest();
	CHECK_FALSE(Has(tag));
}

TEST_CASE_FIXTURE(LinkFixture, "What is picked goes with the Canvas that it leads to")
{
	const std::string before = Text();
	for (const bool isPicking : {true, false}) // With "Pick It on the Canvas", and while the menu is open.
	{
		Link();
		Click(s_Arrow);
		Rest();
		if (isPicking)
		{
			Click("Pick It on the Canvas");
			Rest();
		}
		Run("Entity.Delete", std::format(R"({{"Entities": ["{}"]}})", Options));
		Rest();
		CHECK_FALSE(Has(s_Arrow));
		CHECK_FALSE(Has("A New Button"));
		ClickAt(At(100, 80));
		Rest();
		CHECK_EQ(Selected(), "Play");
		Run("Edit.Undo");
		Run("Edit.Undo");
		Rest();
		CHECK_EQ(Text(), before);
	}
}

TEST_CASE_FIXTURE(LinkFixture, "What is under the pointer may be deleted while it could be picked")
{
	Link();
	Click(s_Arrow);
	Rest();
	Click("Pick It on the Canvas");
	Rest();
	Pick(Play);
	MoveTo(At(100, 80));
	Rest();
	Press(ImGuiKey_Delete);
	Rest();
	CHECK(Editor->Scene().Find(*EntityId::Parse(Play)) == Entity::None);
	CHECK_EQ(Links().size(), 1);
}

TEST_CASE_FIXTURE(LinkFixture, "Del takes away the arrow that was clicked and no other")
{
	const std::string last = Make(R"({"Kind": "Canvas", "Name": "Last", "Size": [200, 120], "Low": [700, 300]})");
	Link(Play);
	Run("Interface.Link", std::format(R"({{"From": "{}", "To": "{}", "By": "{}"}})", Top, last, More));
	Run("Selection.Set", R"({"Entities": []})");
	Rest();
	const auto pick = [&](const char* arrow)
	{
		Click(arrow);
		Rest();
		Press(ImGuiKey_Escape); // The menu.
		Rest();
	};
	pick(s_Arrow);
	Press(ImGuiKey_Delete);
	Rest();
	REQUIRE_EQ(Links().size(), 1);
	pick("Interface/arrow Canvas Last");
	Press(ImGuiMod_Ctrl | ImGuiKey_Z); // Now the first one is there again, at the place of this one.
	Rest();
	Press(ImGuiKey_Delete);
	Rest();
	CHECK_EQ(Links().size(), 2);

	// Nor if something is selected since then, although it cannot be seen on the paper.
	Editor->Hide(*EntityId::Parse(last), true);
	Rest();
	pick(s_Arrow);
	Pick(last);
	Press(ImGuiKey_Delete);
	Rest();
	CHECK_EQ(Links().size(), 2);
}

TEST_CASE_FIXTURE(LinkFixture, "An arrow gets a button of its own from its menu, in one step")
{
	Link();
	const size_t steps = Steps();
	Click(s_Arrow);
	Rest();
	Click("A New Button");
	Rest();
	const std::string words = Get<Label>(LabelOf(Editor->Scene(), Editor->Scene().Find(Links()[0].By)).ToText()).Text;
	CHECK_EQ(words, "Options");
	CHECK_EQ(Steps(), steps + 1);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	CHECK_FALSE(Links()[0].By);
}

TEST_CASE_FIXTURE(LinkFixture, "An arrow is pulled out of a button to the Canvas that it opens")
{
	CHECK_FALSE(Has("Interface/link handle"));
	Pick(Play);
	const size_t steps = Steps();
	DragHandleTo(OnOptions());
	REQUIRE_EQ(Links().size(), 1);
	CHECK_EQ(By(), "Play");
	CHECK_EQ(Links()[0].To.ToText(), Options);
	CHECK_FALSE(Get<Canvas>(Options).IsShown); // Until it is opened.
	CHECK_EQ(Steps(), steps + 1);

	const std::string before = Text(); // Over what it comes from nothing happens.
	DragHandleTo(At(300, 200));
	CHECK_EQ(Text(), before);
}

TEST_CASE_FIXTURE(LinkFixture, "An arrow is pulled from one Canvas to another, and then one says what opens it")
{
	Pick(Top);
	DragHandleTo(OnOptions());
	REQUIRE_EQ(Links().size(), 1);
	CHECK_FALSE(Links()[0].By);
	Click("Play"); // It asks right there.
	Rest();
	CHECK_EQ(By(), "Play");

	Pick(Top);
	DragHandleTo(OnOptions()); // Another one, for another button.
	Click("More");
	Rest();
	CHECK_EQ(Links().size(), 2);
	CHECK_EQ(By(1), "More");
}

TEST_CASE_FIXTURE(LinkFixture, "An arrow that is let go over nothing leads to a new Canvas there")
{
	Pick(Play);
	const size_t steps = Steps();
	const ImVec2 at = At(240, 420);
	DragHandleTo(at);
	REQUIRE_EQ(Links().size(), 1);
	const std::string made = Links()[0].To.ToText();
	CHECK_NE(made, Options);
	CHECK_EQ(Get<Canvas>(made).Size, vec2(480, 270));
	CHECK_EQ(Get<Canvas>(made).Place.x, 0);
	CHECK_GT(Get<Canvas>(made).Place.y, 400);
	CHECK_EQ(By(), "Play");
	CHECK_EQ(Steps(), steps + 1);
}

TEST_CASE_FIXTURE(LinkFixture, "With the tool for links one drags from one thing to the next")
{
	ClickAt(At(300, 200)); // The keys are the page's.
	Press(ImGuiKey_L);
	Drag(At(100, 180), OnOptions());
	Rest();
	REQUIRE_EQ(Links().size(), 1);
	CHECK_EQ(By(), "More");
	CHECK_EQ(Tree(), "Canvas(Play(Label) More(Label) Title) Options"); // Nothing was drawn.
}

TEST_CASE_FIXTURE(LinkFixture, "An arrow is taken away with Del, and comes back with Ctrl and Z")
{
	Link(Play);
	Click(s_Arrow);
	Rest();
	Press(ImGuiKey_Escape); // The menu.
	Rest();
	Press(ImGuiKey_Delete);
	Rest();
	CHECK(Links().empty());
	CHECK_FALSE(Has(s_Arrow));
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	CHECK_EQ(Links().size(), 1);
	CHECK(Has(s_Arrow));
}

TEST_CASE_FIXTURE(LinkFixture, "What is linked goes with an arrow whose ends are gone")
{
	Link(Play);
	Run("Entity.Delete", std::format(R"({{"Entities": ["{}"]}})", Play));
	Rest();
	REQUIRE(Has(s_Arrow)); // It asks again.
	Click(s_Arrow);
	Rest();
	Click("More");
	Rest();
	CHECK_EQ(By(), "More");
	Run("Entity.Delete", std::format(R"({{"Entities": ["{}"]}})", Options));
	Rest();
	CHECK_FALSE(Has(s_Arrow));
}

TEST_CASE_FIXTURE(LinkFixture, "Nothing is linked while a game is played")
{
	Link(Play);
	Run("Play.Start");
	Shared().Show(Ui::PanelId::GameInterface);
	Rest();
	REQUIRE(Has("Interface/sheet Canvas"));
	const std::string before = Text();
	ClickAt(At(100, 80));
	Rest();
	CHECK_FALSE(Has("Interface/link handle"));
	if (Has(s_Arrow))
		Click(s_Arrow);
	Rest();
	CHECK_FALSE(Has("On Top of It"));
	Run("Play.Stop");
	CHECK_EQ(Text(), before);
}

TEST_CASE_FIXTURE(LinkFixture, "The Details of a button say what it opens, and those of a Canvas what opens what")
{
	Pick(Play);
	Click("Details/##opens");
	Rest();
	Choose("Options");
	REQUIRE_EQ(Links().size(), 1);
	CHECK_EQ(By(), "Play");
	Click("Details/##opens way");
	Rest();
	Choose("On top of it");
	CHECK_EQ(Links()[0].Opens, CanvasOpening::OnTop);

	Pick(Top);
	Click("Details/##link item 0");
	Rest();
	Choose(R"(More "Button")");
	CHECK_EQ(By(), "More");
	Click("Details/##add link");
	Rest();
	Choose("Options");
	CHECK_EQ(Links().size(), 2);
	Click("Details/##remove link 0");
	Rest();
	REQUIRE_EQ(Links().size(), 1);
	CHECK_FALSE(Links()[0].By);

	Pick(More);
	CHECK_EQ(Links().size(), 1);
	Click("Details/##opens");
	Rest();
	Choose("Options");
	CHECK_EQ(Links().size(), 2);
	Click("Details/##opens");
	Rest();
	Choose("Nothing");
	CHECK_EQ(Links().size(), 1);
}

TEST_SUITE_END();
