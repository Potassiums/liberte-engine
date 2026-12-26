// The Interface page, used with the mouse and the keys.
#include "Editor/WindowFixture.h"
#include "Engine/Core/Image.h"
#include "Engine/Interface/Font.h"
#include "Engine/Interface/InterfaceComponents.h"

#include <doctest/doctest.h>

#include <format>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

// A project with the page in front, and a Screen of 480 by 270 at 100 %: a unit is a pixel of the window.
struct PageFixture : WindowFixture
{
	PageFixture()
		: WindowFixture(false, {1600, 1000})
	{
		MakeProject();
		HalveBelowViewport();
		Shared().Show(Ui::PanelId::GameInterface);
		Rest();
	}
	std::string Make(const std::string& arguments)
	{
		const std::string id = Run("Interface.Create", arguments).Find("Entity")->AsString();
		Rest();
		return id;
	}
	void MakeScreen()
	{
		Top = Make(R"({"Kind": "Screen", "Size": [480, 270]})");
		Click("Interface/plain size");
		Click("Interface/##snap to others"); // Off, until a test is about that.
		Rest();
	}
	std::string Put(const char* kind, const char* name, vec2 low, vec2 size, const std::string& parent = {})
	{
		return Make(std::format(R"({{"Kind": "{}", "Name": "{}", "Parent": "{}", "Low": [{}, {}], "Size": [{}, {}]}})",
			kind, name, parent.empty() ? Top : parent, low.x, low.y, size.x, size.y));
	}
	ImVec2 At(float x, float y, const char* sheet = "Interface/sheet Screen") // This unit of the Screen in the window.
	{
		const ImVec2 title = PlaceOf(sheet);
		return {title.x - 10 + x, title.y + 12 + y};
	}
	void DragBy(std::string_view name, float x, float y)
	{
		const ImVec2 at = PlaceOf(name);
		Drag(at, {at.x + x, at.y + y});
		Rest();
	}
	void With(ImGuiKey mod, const std::function<void()>& what) // While it is held.
	{
		Hold(mod, true);
		what();
		Hold(mod, false);
		Rest();
	}

	// The Content Browser is on another page. Whoever drags something waits on the button of this one.
	void Bring(std::string_view asset)
	{
		Shared().Show(Ui::PanelId::Browser);
		Rest();
		const ImVec2 from = PlaceOf(std::format("Content Browser/{}", asset));
		MoveTo(from);
		Button(true);
		MoveTo({from.x + 10, from.y + 5});
		MoveTo(PlaceOf("##shell/Interface###page Interface"));
		for (int i = 0; i < 40; i++)
			Step();
	}
	void LetGo(ImVec2 at)
	{
		MoveTo({at.x + 5, at.y});
		MoveTo(at);
		Step();
		Button(false);
		Rest();
	}

	std::string PlaceNow(const std::string& id) // "20 30 400 32", as the numbers at the side say it.
	{
		const Json read = Run("Interface.Read", R"({"Width": 480, "Height": 270})");
		for (const Json& screen : read.Find("Screens")->AsArray())
			for (const Json& box : screen.Find("Boxes")->AsArray())
				if (box.Find("Entity")->AsString() == id)
				{
					std::string out;
					for (const Json& number : box.Find("Pixels")->AsArray())
						out += std::format("{}{:g}", out.empty() ? "" : " ", number.AsReal());
					return out;
				}
		return "nowhere";
	}
	std::string Selected()
	{
		std::string names;
		for (const EntityId id : Shared().Selected())
			names += (names.empty() ? "" : " ") + Editor->Scene().NameOf(Editor->Scene().Find(id));
		return names;
	}
	size_t Steps() { return Run("Edit.History").Find("Done")->AsArray().size(); }
	std::string Named(std::string_view name) // The id of the last one that is called that.
	{
		std::string id;
		for (const World::OutlineEntry& entry : Editor->Scene().Outline())
			if (Editor->Scene().NameOf(entry.At) == name)
				id = Editor->Scene().IdOf(entry.At).ToText();
		REQUIRE_MESSAGE(!id.empty(), "There is no ", std::string(name), " in ", Tree());
		return id;
	}

	std::string Top;
};

} // namespace

TEST_SUITE_BEGIN("InterfacePage");

TEST_CASE_FIXTURE(PageFixture, "A distance to the left or upward is as long as one to the right or down")
{
	for (const float points : {0.2f, 1.0f, 32.0f, 53.5f})
		CHECK_EQ(Ui::Pixels(-points), -Ui::Pixels(points));
	CHECK_EQ(Ui::Pixels(0), 0);
}

TEST_CASE_FIXTURE(PageFixture, "A scene without a Screen gets one of a size that one chooses")
{
	Click("Interface/New Screen");
	Rest();
	Click("1280 x 720");
	Rest();
	CHECK_EQ(Tree(), "Screen");
	CHECK_EQ(Get<Screen>(Named("Screen")).Size, vec2(1280, 720));
	CHECK_EQ(Selected(), "Screen");
	CHECK(Has("Interface/sheet Screen"));
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK_EQ(Tree(), "");
}

TEST_CASE_FIXTURE(PageFixture, "A tool draws something new where the mouse is dragged, or puts it where one clicks")
{
	MakeScreen();
	Click("Interface/##tool Panel");
	Drag(At(20, 30), At(220, 130));
	Rest();
	CHECK_EQ(Tree(), "Screen(Panel)");
	CHECK_EQ(PlaceNow(Named("Panel")), "20 30 200 100");
	CHECK_EQ(Selected(), "Panel");
	CHECK_FALSE(Item("Interface/##tool Panel").IsEnabled == false);

	// The tool was for one of them. The next drag moves it.
	Drag(At(100, 80), At(110, 80));
	CHECK_EQ(PlaceNow(Named("Panel")), "30 30 200 100");

	// With its key, on the Panel: it belongs to it then. A click gives it its usual size, around the pointer.
	Press(ImGuiKey_B);
	ClickAt(At(130, 80));
	Rest();
	CHECK_EQ(Tree(), "Screen(Panel(Button(Label)))");
	const std::string button = Named("Button");
	const Box& box = Get<Box>(button);
	const vec2 low = glm::round(vec2(130, 80) - box.Size / 2.0f);
	CHECK_EQ(PlaceNow(button), std::format("{:g} {:g} {:g} {:g}", low.x, low.y, box.Size.x, box.Size.y));

	// Beyond every Screen nothing can be drawn, and that is said.
	Press(ImGuiKey_P);
	ClickAt(At(-60, 40));
	CHECK_EQ(Tree(), "Screen(Panel(Button(Label)))");
	Press(ImGuiKey_Escape);
}

TEST_CASE_FIXTURE(PageFixture, "What is new holds on to the edges that are near")
{
	MakeScreen();
	Press(ImGuiKey_R);
	Drag(At(380, 200), At(470, 260));
	Rest();
	CHECK_EQ(Get<Box>(Named("Panel")).Anchor, BoxAnchor::BottomRight);
	CHECK_EQ(PlaceNow(Named("Panel")), "380 200 90 60");
	Press(ImGuiMod_Ctrl | ImGuiKey_Z); // All of it is one step.
	CHECK_EQ(Tree(), "Screen");
}

TEST_CASE_FIXTURE(PageFixture, "A Box is moved with the mouse in one step, and Esc leaves nothing of it")
{
	MakeScreen();
	const std::string panel = Put("Panel", "Life", {20, 30}, {100, 60});
	const size_t steps = Steps();
	DragBy("Interface/box Life", 40, 25);
	CHECK_EQ(PlaceNow(panel), "60 55 100 60");
	CHECK_EQ(Selected(), "Life");
	CHECK_EQ(Steps(), steps + 1);

	With(ImGuiMod_Shift, [&] { DragBy("Interface/box Life", 50, 9); }); // Along one axis.
	CHECK_EQ(PlaceNow(panel), "110 55 100 60");

	const ImVec2 at = PlaceOf("Interface/box Life");
	const std::string before = Text();
	const size_t now = Steps();
	MoveTo(at);
	Button(true);
	MoveTo({at.x + 30, at.y});
	MoveTo({at.x + 60, at.y + 10});
	CHECK_EQ(PlaceNow(panel), "170 65 100 60");
	Press(ImGuiKey_Escape);
	Button(false);
	Rest();
	CHECK_EQ(Text(), before);
	CHECK_EQ(Steps(), now);
}

TEST_CASE_FIXTURE(PageFixture, "What is moved stops in line with others, unless Ctrl is held")
{
	MakeScreen();
	Click("Interface/##snap to others");
	Put("Panel", "Still", {200, 30}, {100, 60});
	const std::string moved = Put("Panel", "Moved", {20, 150}, {80, 40});
	DragBy("Interface/box Moved", 177, 13); // Its left edge comes to 197.
	CHECK_EQ(PlaceNow(moved), "200 163 80 40");
	With(ImGuiMod_Ctrl, [&] { DragBy("Interface/box Moved", 3, 2); });
	CHECK_EQ(PlaceNow(moved), "203 165 80 40");
	DragBy("Interface/box Moved", 30, 0); // Nothing is near there.
	CHECK_EQ(PlaceNow(moved), "233 165 80 40");
	DragBy("Interface/box Moved", -21, 0); // Its middle would come to 252: that of the other one is 250.
	CHECK_EQ(PlaceNow(moved), "210 165 80 40");
}

TEST_CASE_FIXTURE(PageFixture, "The handles change the size")
{
	MakeScreen();
	const std::string panel = Put("Panel", "Life", {100, 60}, {120, 60});
	ClickAt(PlaceOf("Interface/box Life"));
	DragBy("Interface/hold 1 1", 30, 20);
	CHECK_EQ(PlaceNow(panel), "100 60 150 80");
	DragBy("Interface/hold 0 0.5", 10, 40);
	CHECK_EQ(PlaceNow(panel), "110 60 140 80");
	With(ImGuiMod_Shift, [&] { DragBy("Interface/hold 1 1", 70, 0); }); // In the same shape.
	CHECK_EQ(PlaceNow(panel), "110 60 210 120");
	With(ImGuiMod_Alt, [&] { DragBy("Interface/hold 1 0.5", -20, 0); }); // From the middle.
	CHECK_EQ(PlaceNow(panel), "130 60 170 120");

	// Two at once keep their places in the frame around them.
	const std::string other = Put("Panel", "Other", {130, 200}, {170, 40});
	Run("Selection.Set", SessionFixture::With(R"({"Entities": [$1, $2]})", {panel, other}));
	Rest();
	DragBy("Interface/hold 1 0.5", 34, 0);
	CHECK_EQ(PlaceNow(panel), "130 60 204 120");
	CHECK_EQ(PlaceNow(other), "130 200 204 40");
}

TEST_CASE_FIXTURE(PageFixture, "A text that is made narrower is broken into lines, and gets as high as those are")
{
	MakeScreen();
	const std::string text =
		Make(R"({"Kind": "Text", "Name": "Words", "Low": [40, 40], "Text": "Nothing to see here", "Parent": ")" + Top +
			 "\"}");
	CHECK_FALSE(Get<Label>(text).Wraps);
	ClickAt(PlaceOf("Interface/box Words"));
	const float right = PlaceOf("Interface/hold 1 1").x, high = PlaceOf("Interface/hold 1 1").y;
	Drag(PlaceOf("Interface/hold 1 1"), {right - 150, high});
	Rest();
	CHECK(Get<Label>(text).Wraps);
	CHECK(PlaceOf("Interface/hold 1 1").y > high + 20);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	CHECK_FALSE(Get<Label>(text).Wraps);
	CHECK_EQ(PlaceOf("Interface/hold 1 1").x, right);
}

TEST_CASE_FIXTURE(PageFixture, "Beside a corner it is turned")
{
	MakeScreen();
	const std::string panel = Put("Panel", "Life", {150, 80}, {100, 100});
	ClickAt(PlaceOf("Interface/box Life"));
	const ImVec2 middle = PlaceOf("Interface/box Life"), corner = PlaceOf("Interface/hold 1 1");
	Drag({corner.x + 10, corner.y + 10},
		{middle.x - 60, middle.y + 60}); // From below at the right to the left: a quarter.
	Rest();
	CHECK_EQ(Get<Box>(panel).Turn, doctest::Approx(90));
	CHECK_EQ(Get<Box>(panel).Size, vec2(100));
}

TEST_CASE_FIXTURE(PageFixture, "Dropped on another Box it belongs to that one and stays where it is")
{
	MakeScreen();
	const std::string frame = Put("Panel", "Frame", {200, 40}, {200, 180}),
					  item = Put("Panel", "Item", {20, 40}, {60, 40});
	DragBy("Interface/box Item", 230, 60);
	CHECK_EQ(Tree(), "Screen(Frame(Item))");
	CHECK_EQ(PlaceNow(item), "250 100 60 40");
	CHECK_EQ(Get<Box>(item).Position, vec2(50, 60));

	// It can be taken out again, and with the space bar held it stays where it belongs.
	ClickAt(PlaceOf("Interface/box Item"));
	With(ImGuiKey_Space, [&] { DragBy("Interface/box Item", -220, 0); });
	CHECK_EQ(Tree(), "Screen(Frame(Item))");
	CHECK_EQ(PlaceNow(item), "30 100 60 40");
	DragBy("Interface/box Item", 0, 10);
	CHECK_EQ(Tree(), "Screen(Frame Item)");
	CHECK_EQ(PlaceNow(item), "30 110 60 40");
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK_EQ(Tree(), "Screen(Frame(Item))");
	CHECK_EQ(PlaceNow(item), "30 100 60 40");
}

TEST_CASE_FIXTURE(PageFixture, "In a row things change places")
{
	MakeScreen();
	const std::string row = Put("Row", "Slots", {40, 100}, {300, 60});
	for (const char* name : {"A", "B", "C"})
		Put("Panel", name, {0, 0}, {60, 60}, row);
	CHECK_EQ(Tree(), "Screen(Slots(A B C))");
	ClickAt(PlaceOf("Interface/box A")); // That is the row, and the second click goes into it.
	CHECK_EQ(Selected(), "Slots");
	ClickAt(PlaceOf("Interface/box A"));
	CHECK_EQ(Selected(), "A");
	const std::string before = PlaceNow(Named("A"));
	DragBy("Interface/box A", 100, 0); // Behind B, the middle of which is 70 away.
	CHECK_EQ(Tree(), "Screen(Slots(B A C))");
	CHECK_EQ(PlaceNow(Named("B")), before);
	Press(ImGuiKey_LeftArrow);
	CHECK_EQ(Tree(), "Screen(Slots(A B C))");

	// Something from elsewhere goes to where the line shows.
	Put("Panel", "D", {400, 20}, {50, 50});
	const ImVec2 from = PlaceOf("Interface/box D"), b = PlaceOf("Interface/box B");
	Drag(from, {b.x - 20, b.y});
	Rest();
	CHECK_EQ(Tree(), "Screen(Slots(A D B C))");
	Drag(PlaceOf("Interface/box C"), At(400, 30));
	Rest();
	CHECK_EQ(Tree(), "Screen(Slots(A D B) C)");
	Drag(PlaceOf("Interface/box C"), PlaceOf("Interface/box B")); // In the middle of it: into it.
	Rest();
	CHECK_EQ(Tree(), "Screen(Slots(A D B(C)))");
}

TEST_CASE_FIXTURE(PageFixture, "Alt drags a copy, and Esc takes it away again")
{
	MakeScreen();
	const std::string panel = Put("Panel", "Life", {20, 30}, {100, 60});
	With(ImGuiMod_Alt, [&] { DragBy("Interface/box Life", 150, 0); });
	CHECK_EQ(Tree(), "Screen(Life Life 2)");
	CHECK_EQ(PlaceNow(panel), "20 30 100 60");
	CHECK_EQ(PlaceNow(Named("Life 2")), "170 30 100 60");
	CHECK_EQ(Selected(), "Life 2");

	const std::string before = Text();
	const ImVec2 at = PlaceOf("Interface/box Life 2");
	Hold(ImGuiMod_Alt, true);
	MoveTo(at);
	Button(true);
	MoveTo({at.x, at.y + 40});
	MoveTo({at.x, at.y + 80});
	CHECK_EQ(Tree(), "Screen(Life Life 2 Life 3)");
	Press(ImGuiKey_Escape);
	Button(false);
	Hold(ImGuiMod_Alt, false);
	Rest();
	CHECK_EQ(Text(), before);
	CHECK_EQ(Selected(), "Life 2"); // As before.
}

TEST_CASE_FIXTURE(
	PageFixture, "A copy out of the menu lies a little aside, and nothing of it hangs on what is dragged next")
{
	MakeScreen();
	Put("Panel", "A", {20, 30}, {100, 60});
	const std::string other = Put("Panel", "B", {300, 30}, {100, 60});
	const size_t steps = Steps();
	ClickAt(PlaceOf("Interface/box A"), 1);
	Rest();
	Click("Duplicate");
	Rest();
	const std::string tree = Tree();
	CHECK_EQ(Selected(), "A 2");
	CHECK_EQ(PlaceNow(Named("A 2")), "25 35 100 60");
	CHECK_EQ(Steps(), steps + 1);

	const ImVec2 at = PlaceOf("Interface/box B");
	MoveTo(at);
	Button(true);
	MoveTo({at.x + 20, at.y + 20});
	MoveTo({at.x + 40, at.y + 40});
	Press(ImGuiKey_Escape);
	Button(false);
	Rest();
	CHECK_EQ(Tree(), tree);
	CHECK_EQ(PlaceNow(other), "300 30 100 60");
	CHECK_EQ(Steps(), steps + 1);
	DragBy("Interface/box B", 10, 0);
	CHECK_EQ(Steps(), steps + 2);
}

TEST_CASE_FIXTURE(PageFixture, "What was cut waits until it has found a place")
{
	MakeScreen();
	Put("Panel", "A", {20, 30}, {100, 60});
	Put("Panel", "B", {300, 30}, {100, 100});
	const auto pasteInside = [&](const char* box)
	{
		ClickAt(PlaceOf(box), 1);
		Rest();
		Click("Paste Inside");
		Rest();
	};
	ClickAt(PlaceOf("Interface/box A"));
	Press(ImGuiMod_Ctrl | ImGuiKey_X);
	pasteInside("Interface/box A"); // It cannot lie in itself.
	CHECK_EQ(Tree(), "Screen(A B)");
	pasteInside("Interface/box B");
	CHECK_EQ(Tree(), "Screen(B(A))");
}

TEST_CASE_FIXTURE(
	PageFixture, "Pasted again it does not cover what was pasted before, and in the menu it goes where one clicked")
{
	MakeScreen();
	Put("Panel", "A", {20, 30}, {100, 60});
	ClickAt(PlaceOf("Interface/box A"));
	Press(ImGuiMod_Ctrl | ImGuiKey_C);
	Press(ImGuiMod_Ctrl | ImGuiKey_V);
	Rest();
	Press(ImGuiMod_Ctrl | ImGuiKey_V);
	Rest();
	CHECK_EQ(PlaceNow(Named("A 2")), "25 35 100 60");
	CHECK_EQ(PlaceNow(Named("A 3")), "30 40 100 60");

	ClickAt(At(300, 200), 1);
	Rest();
	Click("Paste");
	Rest();
	CHECK_EQ(PlaceNow(Named("A 4")), "250 170 100 60");

	// A Screen is no part of another one. What was copied before is still there.
	ClickAt(PlaceOf("Interface/sheet Screen"));
	Press(ImGuiMod_Ctrl | ImGuiKey_C);
	CHECK_NE(Shared().LastRemark.Text.find("Duplicate"), std::string::npos);
	Press(ImGuiMod_Ctrl | ImGuiKey_V);
	Rest();
	CHECK_EQ(PlaceNow(Named("A 5")), "35 45 100 60");
}

TEST_CASE_FIXTURE(PageFixture, "The menu selects what something lies in")
{
	MakeScreen();
	const std::string frame = Put("Panel", "Frame", {40, 40}, {300, 180}),
					  item = Put("Panel", "Item", {20, 20}, {200, 100}, frame);
	Run("Selection.Set", R"({"Entities": [")" + item + "\"]}");
	Rest();
	ClickAt(PlaceOf("Interface/box Item"), 1);
	Rest();
	Click("Select What It Lies In");
	Rest();
	CHECK_EQ(Selected(), "Frame");
}

TEST_CASE_FIXTURE(PageFixture, "What lies in an entity without a Box stays in there")
{
	MakeScreen();
	const std::string group = Run("Entity.Create", SessionFixture::With(R"({"Name": "Group", "Parent": $1})", {Top}))
								  .Find("Entity")
								  ->AsString();
	const std::string life = Put("Panel", "Life", {20, 30}, {100, 60}, group);
	DragBy("Interface/box Life", 50, 40);
	CHECK_EQ(Tree(), "Screen(Group(Life))");
	CHECK_EQ(PlaceNow(life), "70 70 100 60");
}

TEST_CASE_FIXTURE(PageFixture, "A Box that lies at the top, as in a prefab, is worked on like any other")
{
	const std::string bar = Run("Entity.Create", R"({"Name": "Bar", "Components": {"Box": {"Size": [300, 100]},
		"Picture": {}, "Stack": {}}})")
								.Find("Entity")
								->AsString();
	const std::string item = Put("Panel", "Item", {0, 0}, {60, 40}, bar);
	Click("Interface/canvas"); // The keys belong to this page now.
	Run("Selection.Set", SessionFixture::With(R"({"Entities": [$1, $2]})", {item, bar}));
	Rest();
	Press(ImGuiKey_F);
	Click("Interface/plain size"); // Around the middle, which is now that of the Bar.
	Rest();
	CHECK(Has("Interface/##width"));

	const std::string said = Shared().LastRemark.Text;
	Run("Selection.Set", SessionFixture::With(R"({"Entities": [$1]})", {bar}));
	Rest();
	const ImVec2 at = PlaceOf("Interface/box Bar");
	Drag({at.x + 100, at.y}, {at.x + 130, at.y + 20});
	Rest();
	CHECK_EQ(Get<Box>(bar).Position, vec2(30, 20));
	CHECK_EQ(Shared().LastRemark.Text, said);

	Press(ImGuiMod_Ctrl | ImGuiKey_G); // Into what?
	Rest();
	CHECK_EQ(Tree(), "Bar(Item)");
	CHECK_NE(Shared().LastRemark.Text.find("nothing to put"), std::string::npos);
}

TEST_CASE_FIXTURE(PageFixture, "With Esc a number is what it was, and the rest of the Box as well")
{
	MakeScreen();
	Put("Text", "Words", {20, 30}, {200, 40});
	const std::string words = Named("Words");
	Run("Component.Set",
		SessionFixture::With(R"({"Entities": [$1], "Component": "Box", "Values": {"Fits": "Both"}})", {words}));
	Run("Component.Set",
		SessionFixture::With(R"({"Entities": [$1], "Component": "Label", "Values": {"Wraps": false}})", {words}));
	Run("Selection.Set", SessionFixture::With(R"({"Entities": [$1]})", {words}));
	Rest();
	const std::string before = Text();
	const size_t steps = Steps();
	const ImVec2 at = PlaceOf("Interface/##width");
	MoveTo(at);
	Button(true);
	MoveTo({at.x - 10, at.y});
	MoveTo({at.x - 30, at.y});
	Rest();
	CHECK_NE(Text(), before);
	CHECK(Get<Label>(words).Wraps); // Else it would run out of its Box.
	Press(ImGuiKey_Escape);
	Button(false);
	Rest();
	CHECK_EQ(Text(), before);
	CHECK_EQ(Steps(), steps);

	// The key belongs to the canvas again, and not to the next number.
	Put("Panel", "Next", {20, 100}, {200, 40});
	Run("Selection.Set", SessionFixture::With(R"({"Entities": [$1]})", {words}));
	Rest();
	Drag(PlaceOf("Interface/##x"), {PlaceOf("Interface/##x").x + 10, PlaceOf("Interface/##x").y});
	Press(ImGuiKey_Tab);
	Rest();
	CHECK_EQ(Selected(), "Next");
	CHECK_FALSE(ImGui::GetIO().WantTextInput);
}

TEST_CASE_FIXTURE(PageFixture, "What is drawn in a row stands where one began")
{
	MakeScreen();
	const std::string row = Put("Row", "Slots", {20, 20}, {360, 80});
	Put("Panel", "A", {0, 0}, {60, 60}, row);
	Put("Panel", "B", {0, 0}, {60, 60}, row);
	const ImVec2 a = PlaceOf("Interface/box A");
	Press(ImGuiKey_R);
	Drag({a.x - 26, a.y - 10}, {a.x + 10, a.y + 20});
	Rest();
	CHECK_EQ(Tree(), "Screen(Slots(Panel A B))");
	Press(ImGuiKey_B);
	With(ImGuiMod_Ctrl, [&] { ClickAt(PlaceOf("Interface/box B")); }); // On the Screen itself.
	CHECK_EQ(Tree(), "Screen(Slots(Panel A B) Button(Label))");
}

TEST_CASE_FIXTURE(PageFixture, "At any size of the paper things begin at whole units")
{
	MakeScreen();
	Click("Interface/##smaller");
	Click("Interface/##smaller");
	Rest();
	const ImVec2 title = PlaceOf("Interface/sheet Screen");
	Press(ImGuiKey_T);
	ClickAt({title.x + 101, title.y + 77});
	Rest();
	Press(ImGuiKey_Escape);
	Rest();
	const vec2 at = Get<Box>(Named("Text")).Position;
	CHECK_EQ(at, glm::round(at));
}

TEST_CASE_FIXTURE(PageFixture, "Beside a corner a click takes what lies there, and the right button opens its menu")
{
	MakeScreen();
	Put("Panel", "A", {20, 30}, {100, 60});
	Put("Panel", "B", {20, 94}, {100, 60});
	ClickAt(PlaceOf("Interface/box A"));
	CHECK_EQ(Selected(), "A");
	ClickAt(At(30, 104)); // Near enough to the corner of A to turn that one, if one pulls.
	Rest();
	CHECK_EQ(Selected(), "B");
	ClickAt(At(120, 154), 1); // Its own corner.
	Rest();
	CHECK(Has("Put Into"));
	Press(ImGuiKey_Escape);
}

TEST_CASE_FIXTURE(PageFixture, "Something very small can be pulled larger")
{
	MakeScreen();
	const std::string dot = Put("Panel", "Dot", {100, 100}, {2, 2});
	Run("Selection.Set", SessionFixture::With(R"({"Entities": [$1]})", {dot}));
	Rest();
	Drag(At(101, 101), At(141, 131));
	Rest();
	CHECK_EQ(PlaceNow(dot), "100 100 42 32");
}

TEST_CASE_FIXTURE(PageFixture, "What is selected on two Screens moves on both")
{
	MakeScreen();
	const std::string other = Make(R"({"Kind": "Screen", "Name": "Other", "Size": [480, 270]})");
	const std::string a = Put("Panel", "A", {20, 30}, {100, 60}), b = Put("Panel", "B", {40, 50}, {100, 60}, other);
	Run("Selection.Set", SessionFixture::With(R"({"Entities": [$1, $2]})", {b, a}));
	Rest();
	DragBy("Interface/box A", 30, 20);
	CHECK_EQ(Tree(), "Screen(A) Other(B)");
	CHECK_EQ(PlaceNow(a) + ", " + PlaceNow(b), "50 50 100 60, 70 70 100 60");
}

TEST_CASE_FIXTURE(PageFixture, "Esc puts the tool away first")
{
	MakeScreen();
	Put("Panel", "A", {20, 30}, {100, 60});
	ClickAt(PlaceOf("Interface/box A"));
	Press(ImGuiKey_R);
	Press(ImGuiKey_Escape);
	CHECK_EQ(Selected(), "A");
	ClickAt(At(300, 200)); // There is no tool any more.
	Rest();
	CHECK_EQ(Tree(), "Screen(A)");
	ClickAt(PlaceOf("Interface/box A"));
	Press(ImGuiKey_Escape);
	Rest();
	CHECK_EQ(Selected(), "");
}

TEST_CASE_FIXTURE(PageFixture, "In a row the arrows change places in one step, and in a grid in both directions")
{
	MakeScreen();
	const std::string row = Put("Row", "Slots", {20, 20}, {400, 200});
	for (const char* name : {"A", "B", "C", "D", "E", "F"})
		Put("Panel", name, {0, 0}, {40, 40}, row);
	ClickAt(PlaceOf("Interface/box A"));
	for (int i = 0; i < 30; i++) // So that the next one is no double click.
		Step();
	Run("Selection.Set", SessionFixture::With(R"({"Entities": [$1]})", {Named("A")}));
	Rest();
	const size_t steps = Steps();
	Hold(ImGuiKey_RightArrow, true);
	for (int i = 0; i < 60; i++)
		Step();
	Hold(ImGuiKey_RightArrow, false);
	Rest();
	CHECK_EQ(Tree(), "Screen(Slots(B C D E F A))");
	CHECK_EQ(Steps(), steps + 1);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK_EQ(Tree(), "Screen(Slots(A B C D E F))");

	Run("Component.Set",
		SessionFixture::With(R"({"Entities": [$1], "Component": "Stack", "Values": {"PerLine": 3}})", {row}));
	Rest();
	Press(ImGuiKey_DownArrow);
	Rest();
	CHECK_EQ(Tree(), "Screen(Slots(B C D A E F))");
	Press(ImGuiKey_UpArrow);
	Rest();
	CHECK_EQ(Tree(), "Screen(Slots(A B C D E F))");
}

TEST_CASE_FIXTURE(PageFixture, "A prefab that is a Screen stands beside the others, and in a prefab there is one only")
{
	MakeScreen();
	Put("Panel", "A", {20, 30}, {100, 60});
	Run("Prefab.Create", SessionFixture::With(R"({"Entity": $1, "Path": "Menu.prefab"})", {Top}));
	Bring("Menu");
	LetGo(At(240, 130));
	CHECK_EQ(Tree(), "Screen(A) Menu(A)");
	CHECK_EQ(Selected(), "Menu");

	Run("Scene.Open", R"({"Path": "Menu.prefab", "DiscardChanges": true})");
	Shared().Show(Ui::PanelId::GameInterface);
	Rest();
	CHECK_NE(FailureOf("Interface.Create", R"({"Kind": "Screen"})").find("prefab"), std::string::npos);
	const std::string tree = Tree();
	Press(ImGuiKey_S);
	CHECK_NE(Shared().LastRemark.Text.find("prefab"), std::string::npos);
	ClickAt(PlaceOf("Interface/sheet Screen"));
	Rest();
	CHECK_EQ(Tree(), tree);
}

TEST_CASE_FIXTURE(PageFixture, "What is dropped while there is no Screen gets one, in a single step")
{
	REQUIRE(SavePng(Folder / "Courtyard" / "Heart.png", Image(20, 10)).IsOk());
	Run("Asset.Refresh");
	const std::string life = Make(R"({"Kind": "Panel", "Name": "Life", "Size": [300, 200]})");
	Run("Prefab.Create", SessionFixture::With(R"({"Entity": $1, "Path": "Life.prefab"})", {life}));
	const std::string lamp = Run("Entity.Create", R"({"Name": "Lamp"})").Find("Entity")->AsString();
	Run("Prefab.Create", SessionFixture::With(R"({"Entity": $1, "Path": "Lamp.prefab"})", {lamp}));
	const auto drop = [&](const char* asset)
	{
		Run("Scene.New", R"({"DiscardChanges": true})");
		Bring(asset);
		REQUIRE(Has("Interface/New Screen"));
		LetGo(PlaceOf("Interface/New Screen"));
	};
	drop("Heart");
	CHECK_EQ(Tree(), "Screen(Picture)");
	CHECK_EQ(Steps(), 1);
	CHECK_EQ(Get<Box>(Named("Picture")).Size, vec2(20, 10));
	drop("Life");
	CHECK_EQ(Tree(), "Screen(Life)");
	CHECK_EQ(Steps(), 1);
	drop("Lamp"); // It belongs into the world.
	CHECK_EQ(Tree(), "");
}

TEST_CASE_FIXTURE(PageFixture, "On a narrow page nothing is out of reach")
{
	MakeScreen();
	CHECK_FALSE(Has("Interface/##more tools"));
	Size.x = 700;
	Rest();
	const float right = Item("Interface/canvas").Place.Max.x;
	for (const char* name : {"##tool Select", "##tool Button", "##more tools", "View"})
	{
		CAPTURE(name);
		CHECK_LE(Item(std::format("Interface/{}", name)).Place.Max.x, right);
	}
	CHECK_FALSE(Has("Interface/##snap to others")); // It is in the menu, as are the others that found no room.
	Click("Interface/View");
	Rest();
	for (const char* name : {"Shape of the Screens", "The Game", "Snap to Others", "Numbers"})
	{
		CAPTURE(name);
		CHECK(Has(name));
	}
	Press(ImGuiKey_Escape);
	Rest();
	Click("Interface/##more tools");
	Rest();
	Click("Row");
	Rest();
	Drag(PlaceOf("Interface/canvas"), {PlaceOf("Interface/canvas").x + 60, PlaceOf("Interface/canvas").y + 30});
	Rest();
	CHECK_EQ(Tree(), "Screen(Row)");
	for (Size.x = 300; Size.x < 1600; Size.x += 20)
		Step();
}

TEST_CASE_FIXTURE(PageFixture, "A click takes the outer one, a double click what is in it, and Ctrl what is on top")
{
	MakeScreen();
	const std::string frame = Put("Panel", "Frame", {40, 40}, {300, 180}),
					  item = Put("Panel", "Item", {20, 20}, {200, 100}, frame),
					  deep = Put("Panel", "Deep", {20, 20}, {60, 40}, item);
	ClickAt(PlaceOf("Interface/sheet Screen"));
	CHECK_EQ(Selected(), "Screen");
	const ImVec2 at = PlaceOf("Interface/box Deep");
	ClickAt(at);
	CHECK_EQ(Selected(), "Frame");
	for (int i = 0; i < 30; i++) // So that the next one is no double click.
		Step();
	ClickAt(at);
	ClickAt(at);
	CHECK_EQ(Selected(), "Item");
	ClickAt(At(420, 250));
	CHECK_EQ(Selected(), "");
	With(ImGuiMod_Ctrl, [&] { ClickAt(at); });
	CHECK_EQ(Selected(), "Deep");
	Press(ImGuiMod_Shift | ImGuiKey_Enter);
	CHECK_EQ(Selected(), "Item");
	Press(ImGuiKey_Enter);
	CHECK_EQ(Selected(), "Deep");

	// What is selected elsewhere is selected here.
	Run("Selection.Set", R"({"Entities": [")" + frame + "\"]}");
	Rest();
	CHECK(Has("Interface/hold 1 1"));
	CHECK_EQ(PlaceOf("Interface/hold 1 1").x, At(340, 220).x);
}

TEST_CASE_FIXTURE(PageFixture, "A drag over the paper selects what it touches")
{
	MakeScreen();
	const std::string all = Put("Box", "All", {0, 0}, {480, 270}); // Nothing to see: it is looked through.
	Put("Panel", "A", {20, 20}, {60, 40}, all);
	Put("Panel", "B", {120, 20}, {60, 40}, all);
	Put("Panel", "C", {20, 200}, {60, 40}, all);
	Drag(At(10, 10), At(130, 100));
	CHECK_EQ(Selected(), "A B");
	With(ImGuiMod_Shift, [&] { ClickAt(PlaceOf("Interface/box A")); });
	CHECK_EQ(Selected(), "B");
}

TEST_CASE_FIXTURE(PageFixture, "The arrow keys move by a unit, and all of one press is one step")
{
	MakeScreen();
	const std::string panel = Put("Panel", "Life", {20, 30}, {100, 60});
	ClickAt(PlaceOf("Interface/box Life"));
	const size_t steps = Steps();
	Hold(ImGuiKey_RightArrow, true);
	for (int i = 0; i < 40; i++)
		Step();
	Hold(ImGuiKey_RightArrow, false);
	const float gone = Get<Box>(panel).Position.x - 20;
	CHECK(gone > 3);
	CHECK_EQ(Steps(), steps + 1);
	Press(ImGuiMod_Shift | ImGuiKey_DownArrow);
	CHECK_EQ(PlaceNow(panel), std::format("{:g} 40 100 60", 20 + gone));
	CHECK_EQ(Steps(), steps + 2);
}

TEST_CASE_FIXTURE(PageFixture, "The order, a Box around several, and copies in another one by keys")
{
	MakeScreen();
	for (const char* name : {"A", "B", "C"})
		Put("Panel", name, {float(name[0] - 'A') * 100 + 20, 20}, {60, 40});
	ClickAt(PlaceOf("Interface/box A"));
	Press(ImGuiKey_RightBracket);
	CHECK_EQ(Tree(), "Screen(B A C)");
	Press(ImGuiMod_Shift | ImGuiKey_RightBracket);
	CHECK_EQ(Tree(), "Screen(B C A)");
	Press(ImGuiMod_Shift | ImGuiKey_LeftBracket);
	CHECK_EQ(Tree(), "Screen(A B C)");

	With(ImGuiMod_Shift, [&] { ClickAt(PlaceOf("Interface/box B")); });
	Press(ImGuiMod_Ctrl | ImGuiKey_G);
	CHECK_EQ(Tree(), "Screen(Box(A B) C)");
	CHECK_EQ(Selected(), "Box");
	CHECK_EQ(PlaceNow(Named("Box")), "20 20 160 40");

	ClickAt(PlaceOf("Interface/box C"));
	Press(ImGuiMod_Ctrl | ImGuiKey_C);
	Press(ImGuiMod_Ctrl | ImGuiKey_V);
	CHECK_EQ(Tree(), "Screen(Box(A B) C C 2)");
	CHECK_EQ(PlaceNow(Named("C 2")), "225 25 60 40"); // A little aside, so that it is seen.
	Press(ImGuiMod_Ctrl | ImGuiKey_X);
	Run("Selection.Set", R"({"Entities": [")" + Named("A") + "\"]}");
	Rest();
	Press(ImGuiMod_Ctrl | ImGuiKey_V); // Beside A.
	CHECK_EQ(Tree(), "Screen(Box(A B C 2) C)");
	Press(ImGuiKey_Delete);
	CHECK_EQ(Tree(), "Screen(Box(A B) C)");
}

TEST_CASE_FIXTURE(PageFixture, "A double click on a text or a button edits its words")
{
	MakeScreen();
	const std::string button = Make(R"({"Kind": "Button", "Low": [60, 60], "Text": "Play", "Parent": ")" + Top + "\"}");
	const size_t steps = Steps();
	const ImVec2 at = PlaceOf("Interface/box Button");
	ClickAt(at);
	ClickAt(at);
	Rest();
	REQUIRE(Has("Interface/##words"));
	Type("Begin");                                      // Instead of what was there.
	CHECK_EQ(Get<Label>(Named("Label")).Text, "Begin"); // It is seen while it is typed.
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_FALSE(Has("Interface/##words"));
	CHECK_EQ(Get<Label>(Named("Label")).Text, "Begin");
	CHECK_EQ(Steps(), steps + 1);

	ClickAt({at.x, at.y + 1});
	ClickAt({at.x, at.y + 1});
	Rest();
	Type("Nothing");
	Press(ImGuiKey_Escape);
	Rest();
	CHECK_EQ(Get<Label>(Named("Label")).Text, "Begin");
	CHECK_EQ(Steps(), steps + 1);
}

TEST_CASE_FIXTURE(PageFixture, "The numbers at the side, the anchors and what puts things in line")
{
	MakeScreen();
	const std::string panel = Put("Panel", "Life", {20, 30}, {100, 60});
	ClickAt(PlaceOf("Interface/box Life"));
	DoubleClick("Interface/##x");
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("48");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_EQ(PlaceNow(panel), "48 30 100 60");

	Click("Interface/BottomRight");
	CHECK_EQ(Get<Box>(panel).Anchor, BoxAnchor::BottomRight);
	CHECK_EQ(PlaceNow(panel), "48 30 100 60"); // It stays where it is,
	With(ImGuiMod_Shift, [&] { Click("Interface/BottomRight"); });
	CHECK_EQ(PlaceNow(panel), "380 210 100 60"); // or goes there.

	Click("Interface/##align Left");
	CHECK_EQ(PlaceNow(panel), "0 210 100 60");
	Click("Interface/##align MiddleX");
	CHECK_EQ(PlaceNow(panel), "190 210 100 60");
}

TEST_CASE_FIXTURE(PageFixture, "On a screen of another shape one sees what the anchors do, and can still move things")
{
	MakeScreen();
	const std::string panel = Put("Panel", "Life", {370, 10}, {100, 60});
	Run("Interface.Anchor", R"({"Entities": [")" + panel + R"("], "Anchor": "TopRight"})");
	Click("Interface/shape");
	Rest();
	Click("4:3");
	Rest();
	Click("Interface/plain size");
	Rest();
	// 480 by 270 is shown as 480 by 360: as wide, and higher.
	CHECK_EQ(PlaceOf("Interface/box Life").x, At(420, 40).x);
	DragBy("Interface/box Life", -20, 30);
	CHECK_EQ(PlaceNow(panel), "350 40 100 60");
	Click("Interface/BottomRight");
	Rest();
	CHECK_EQ(PlaceNow(panel), "350 40 100 60");
}

TEST_CASE_FIXTURE(PageFixture, "While a game is played nothing can be changed")
{
	MakeScreen();
	const std::string panel = Put("Panel", "Life", {20, 30}, {100, 60});
	Run("Play.Start");
	Rest();
	ClickAt(PlaceOf("Interface/box Life"));
	CHECK_EQ(Selected(), "Life");
	DragBy("Interface/box Life", 40, 0);
	Press(ImGuiKey_Delete);
	Press(ImGuiKey_RightArrow);
	CHECK_FALSE(Item("Interface/##tool Panel").IsEnabled);
	Run("Play.Stop");
	Rest();
	CHECK_EQ(PlaceNow(panel), "20 30 100 60");
}

TEST_CASE_FIXTURE(PageFixture, "Two Screens lie side by side, and things go from one to the other")
{
	MakeScreen();
	const std::string panel = Put("Panel", "Life", {380, 30}, {80, 60}),
					  menu = Make(R"({"Kind": "Screen", "Name": "Menu", "Size": [480, 270]})");
	Click("Interface/plain size");
	Rest();
	const ImVec2 left = At(0, 0), right = At(0, 0, "Interface/sheet Menu");
	CHECK(right.x > left.x + 480);
	CHECK_EQ(right.y, left.y);
	const ImVec2 from = PlaceOf("Interface/box Life");
	Drag(from, {right.x + 60, from.y});
	Rest();
	CHECK_EQ(Tree(), "Screen Menu(Life)");
	CHECK_EQ(PlaceNow(panel), "20 30 80 60");
}

TEST_CASE_FIXTURE(PageFixture, "The menu Create makes a Screen if there is none, and goes to the page")
{
	Shared().Show(Ui::PanelId::Browser);
	Rest();
	Click("##shell/create button");
	Rest();
	Click("Interface"); // The group lies over the page of that name.
	Rest();
	Click("Button");
	Rest();
	CHECK_EQ(Tree(), "Screen(Button(Label))");
	CHECK_EQ(Selected(), "Button");
	CHECK(Has("Interface/sheet Screen"));
}

TEST_CASE_FIXTURE(PageFixture, "The menus of the right button")
{
	MakeScreen();
	ClickAt(At(100, 100), 1);
	Rest();
	Click("Button");
	Rest();
	CHECK_EQ(Tree(), "Screen(Button(Label))");
	ClickAt(PlaceOf("Interface/box Button"), 1);
	Rest();
	Click("Duplicate");
	Rest();
	CHECK_EQ(Tree(), "Screen(Button(Label) Button 2(Label))");
	ClickAt(PlaceOf("Interface/sheet Screen"), 1);
	Rest();
	Click("Shown");
	Rest();
	CHECK_FALSE(Get<Screen>(Top).IsShown);
}

TEST_CASE_FIXTURE(PageFixture, "What a click makes is one step")
{
	MakeScreen();
	const size_t steps = Steps();
	Press(ImGuiKey_R);
	ClickAt(At(130, 80));
	Rest();
	CHECK_EQ(Tree(), "Screen(Panel)");
	CHECK_EQ(Steps(), steps + 1);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK_EQ(Tree(), "Screen");
}

TEST_CASE_FIXTURE(PageFixture, "Textures, fonts and prefabs are dropped onto a Screen")
{
	const std::filesystem::path project = Folder / "Courtyard";
	REQUIRE(SavePng(project / "Heart.png", Image(20, 10)).IsOk());
	REQUIRE(WriteTextFile(project / "Broken.png", "no picture").IsOk());
	std::filesystem::copy_file(
		PathFromUtf8(TESTS_FOLDER) / "../engine/Fonts/Inter-SemiBold.ttf", project / "Title.ttf");
	Run("Asset.Refresh");
	MakeScreen();
	const std::string life = Put("Panel", "Life", {20, 30}, {100, 60});
	const auto drop = [&](const char* asset, vec2 at)
	{
		Bring(asset);
		REQUIRE(Has("Interface/sheet Screen"));
		LetGo(At(at.x, at.y));
	};
	Run("Selection.Set", SessionFixture::With(R"({"Entities": [$1]})", {life}));
	const size_t steps = Steps();
	drop("Broken", {300, 200}); // Nothing comes of it, and what was selected stays where it is.
	CHECK_EQ(Tree(), "Screen(Life)");
	CHECK_EQ(PlaceNow(life), "20 30 100 60");
	CHECK_EQ(Steps(), steps);

	drop("Heart", {300, 200});
	CHECK_EQ(Tree(), "Screen(Life Picture)");
	CHECK_EQ(PlaceNow(Named("Picture")), "290 195 20 10");
	CHECK_EQ(Steps(), steps + 1);

	const std::string words = Put("Text", "Words", {200, 20}, {100, 40});
	drop("Title", {210, 24});
	const AssetEntry* font = Editor->Assets().Find(Get<Label>(words).Font);
	CHECK_MESSAGE((font && font->Name == "Title"), Tree(), " ", PlaceNow(words));

	Run("Prefab.Create", SessionFixture::With(R"({"Entity": $1, "Path": "Life.prefab"})", {life}));
	drop("Life", {300, 100});
	CHECK_EQ(Tree(), "Screen(Life Picture Words Life)");
	CHECK_EQ(PlaceNow(Named("Life")), "250 70 100 60");
}

// Somebody else, such as an agent, works in the same scene.
TEST_CASE_FIXTURE(PageFixture, "What is taken away while it is dragged is let go")
{
	MakeScreen();
	const std::string life = Put("Panel", "Life", {20, 30}, {100, 60});
	const std::string other = Make(R"({"Kind": "Screen", "Name": "Other", "Size": [480, 270]})");
	const auto drag = [&](ImVec2 from, const std::string& gone)
	{
		MoveTo(from);
		Button(true);
		MoveTo({from.x + 20, from.y + 10});
		MoveTo({from.x + 40, from.y + 20});
		Run("Entity.Delete", SessionFixture::With(R"({"Entities": [$1]})", {gone}));
		MoveTo({from.x + 60, from.y + 30});
		MoveTo({from.x + 80, from.y + 40});
		Button(false);
		Rest();
	};
	SUBCASE("a Box that is moved")
	{
		drag(PlaceOf("Interface/box Life"), life);
		CHECK_EQ(Tree(), "Screen Other");
	}
	SUBCASE("a Box that is pulled larger")
	{
		ClickAt(PlaceOf("Interface/box Life"));
		Rest();
		drag(PlaceOf("Interface/hold 1 1"), life);
		CHECK_EQ(Tree(), "Screen Other");
	}
	SUBCASE("the Screen before it")
	{
		const std::string mark = Put("Panel", "Mark", {20, 30}, {100, 60}, other);
		drag(PlaceOf("Interface/box Mark"), Top);
		CHECK_EQ(Tree(), "Other(Mark)");
	}
	SUBCASE("the Screen on which something is drawn")
	{
		Press(ImGuiKey_R);
		drag(At(50, 50, "Interface/sheet Other"), other);
		CHECK_EQ(Tree(), "Screen(Life)");
	}
	// The mouse is free again.
	if (const std::string tree = Tree(); tree.find("Screen") != std::string::npos)
	{
		const std::string after = Put("Panel", "After", {200, 100}, {100, 60});
		DragBy("Interface/box After", 10, 20);
		CHECK_EQ(PlaceNow(after), "210 120 100 60");
	}
}
