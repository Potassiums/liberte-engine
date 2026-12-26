#include "Editor/SessionFixture.h"
#include "Engine/Game/EngineTypes.h"
#include "Engine/Interface/InterfaceComponents.h"

#include <doctest/doctest.h>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct InterfaceFixture : SessionFixture
{
	InterfaceFixture()
		: SessionFixture(MakeEngineSystems())
	{
	}
	std::string Make(const std::string& arguments, const std::vector<std::string>& ids = {})
	{
		return Run("Interface.Create", With(arguments, ids)).Find("Entity")->AsString();
	}
	void Do(std::string_view command, const std::string& arguments, const std::vector<std::string>& ids)
	{
		Run(command, With(arguments, ids));
	}
	// "20 30 400 32": left, top, width and height in the picture, where a unit is a pixel unless it is said otherwise.
	std::string Where(const std::string& id, const char* size = R"("Width": 1920, "Height": 1080)")
	{
		const Json read = Run("Interface.Read", "{" + std::string(size) + "}");
		for (const Json& canvas : read.Find("Canvases")->AsArray())
			for (const Json& box : canvas.Find("Boxes")->AsArray())
				if (box.Find("Entity")->AsString() == id)
				{
					std::string out;
					for (const Json& number : box.Find("Pixels")->AsArray())
						out += std::format("{}{:g}", out.empty() ? "" : " ", number.AsReal());
					return out;
				}
		return "nowhere";
	}
	// "PauseMenu, a menu, layer 20": what a Canvas is for, and what goes with it.
	std::string Tell(const std::string& id)
	{
		const Canvas& canvas = Get<Canvas>(id);
		return std::format("{}{}{}, layer {}", ToJson(canvas.Purpose).AsString(), canvas.IsShown ? ", shown" : "",
			canvas.IsMenu ? ", a menu" : "", canvas.Layer);
	}
	std::string AnchorNow(const std::string& id) { return ToJson(Get<Box>(id).Anchor).AsString(); }
};

} // namespace

TEST_SUITE_BEGIN("InterfaceCommands");

TEST_CASE_FIXTURE(InterfaceFixture, "What is made for an interface finds a Canvas or gets one")
{
	const std::string button = Make(R"({"Kind": "Button", "Text": "Play"})");
	CHECK_EQ(Tree(), "Canvas(Button(Label))");
	CHECK_EQ(Where(button), "830 506 260 68");
	CHECK_EQ(AnchorNow(button), "Middle");
	const std::string label = Editor->Scene().IdOf(Editor->Scene().ChildrenOf(Find(button))[0]).ToText();
	CHECK_EQ(Get<Label>(label).Text, "Play");
	CHECK_EQ(Where(label), Where(button));

	Make(R"({"Kind": "Button"})"); // Into the same one.
	CHECK_EQ(Tree(), "Canvas(Button(Label) Button 2(Label))");
	Run("Edit.Undo");
	Run("Edit.Undo");
	CHECK_EQ(Tree(), ""); // The Canvas was a part of the same step.
}

TEST_CASE_FIXTURE(InterfaceFixture, "Something new holds on to what it is near")
{
	const auto made = [&](const char* place) { return Make(R"({"Kind": "Panel", )" + std::string(place) + "}"); };
	const auto check = [&](const char* place, const char* anchor, const char* where)
	{
		CAPTURE(place);
		const std::string id = made(place);
		CHECK_EQ(AnchorNow(id), anchor);
		CHECK_EQ(Where(id), where);
	};
	check(R"("Low": [20, 30], "Size": [400, 40])", "TopLeft", "20 30 400 40");
	check(R"("Low": [1500, 1000], "Size": [400, 40])", "BottomRight", "1500 1000 400 40");
	check(R"("Low": [760, 20], "Size": [400, 40])", "Top", "760 20 400 40");
	check(R"("Low": [0, 1000], "Size": [1920, 80])", "BottomEdge", "0 1000 1920 80");
	check(R"("Low": [0, 0], "Size": [300, 1080])", "LeftEdge", "0 0 300 1080");
	check(R"("Low": [0, 0], "Size": [1920, 1080])", "Everything", "0 0 1920 1080");
	check(R"("Low": [20, 30], "Size": [400, 40], "Anchor": "Middle")", "Middle", "20 30 400 40");

	// On a screen of another shape it is still there.
	const std::string corner = made(R"("Low": [1500, 1000], "Size": [400, 40])");
	CHECK_EQ(Where(corner, R"("Width": 2520, "Height": 1080)"), "2100 1000 400 40");
}

TEST_CASE_FIXTURE(InterfaceFixture, "Every kind of part can be made, and lies in the picture")
{
	for (const char* kind : {"Box", "Panel", "Picture", "Text", "Button", "Bar", "Row", "Column"})
	{
		CAPTURE(kind);
		const std::string id = Make(R"({"Kind": ")" + std::string(kind) + "\"}");
		CHECK_NE(Where(id), "nowhere");
		CHECK_EQ(Editor->Scene().NameOf(Find(id)), kind);
	}
	// One for pixel art has units of its own, and what is put on it fits.
	const std::string small = Make(R"({"Kind": "Canvas", "Size": [320, 180], "Name": "Small"})");
	const std::string button = Make(R"({"Kind": "Button", "Parent": $1})", {small});
	CHECK_EQ(Get<Box>(button).Size, vec2(43, 11));
}

TEST_CASE_FIXTURE(InterfaceFixture, "What is wrong about a new part is said")
{
	CHECK_EQ(FailureOf("Interface.Create", R"({"Kind": "Panel", "Size": [-10, 20]})"),
		"a Box cannot be smaller than nothing");
	const std::string canvas = Make(R"({"Kind": "Canvas"})");
	CHECK_EQ(FailureOf("Interface.Create", With(R"({"Kind": "Canvas", "Parent": $1})", {canvas})),
		"a Canvas goes into a Folder or to the top, and \"Canvas\" is no Folder. Leave out Parent");
	CHECK_EQ(FailureOf("Interface.Create", R"({"Kind": "Canvas", "Size": [4, 4]})"),
		"the Size of a Canvas has to be from 16 to 16384 units");
	CHECK_NE(FailureOf("Interface.Create", R"({"Kind": "Panel", "Low": "left"})").find("Interface.Create.Low"),
		std::string::npos);
	CHECK_NE(FailureOf("Interface.Create", R"({"Kind": "Panel", "Anchor": "Corner"})").find("Interface.Create.Anchor"),
		std::string::npos);
	CHECK_NE(FailureOf("Interface.Create", R"({"Kind": "Slider"})").find("Slider"), std::string::npos);
}

TEST_CASE_FIXTURE(InterfaceFixture, "The Box of a Canvas lies nowhere, and that is said")
{
	const std::string canvas = Make(R"({"Kind": "Canvas"})");
	const std::string panel = Make(R"({"Kind": "Panel"})");
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "Box"})", {canvas}));
	const std::string why = "\"Canvas\" has a Canvas and is as large as the picture: its Box does not count";
	CHECK_EQ(FailureOf("Interface.Anchor", With(R"({"Entities": [$1], "Anchor": "Top"})", {canvas})), why);
	CHECK_EQ(FailureOf("Interface.Align", With(R"({"Entities": [$2, $1], "To": "Left"})", {canvas, panel})), why);
	CHECK_EQ(FailureOf("Interface.Wrap", With(R"({"Entities": [$1]})", {canvas})), why);
	CHECK_NE(Where(panel), "nowhere"); // What lies on it is where it was.
}

TEST_CASE_FIXTURE(InterfaceFixture, "Canvases have a place on the paper, which is asked for or free")
{
	const std::string first = Make(R"({"Kind": "Canvas", "Size": [400, 200]})"),
					  second = Make(R"({"Kind": "Canvas", "Size": [400, 200]})"),
					  third = Make(R"({"Kind": "Canvas", "Size": [100, 100], "Low": [10, 500]})");
	const auto place = [&](const std::string& id) { return Get<Canvas>(id).Place; };
	CHECK_EQ(place(first), vec2(0));
	CHECK_EQ(place(second), vec2(424, 0));
	CHECK_EQ(place(third), vec2(10, 500));
	Do("Interface.Place", R"({"Entities": [{"Entity": $1, "Low": [0, 300], "Size": [320, 180]}]})", {second});
	CHECK_EQ(place(second), vec2(0, 300));
	CHECK_EQ(Get<Canvas>(second).Size, vec2(320, 180));
	Run("Edit.Undo");
	CHECK_EQ(place(second), vec2(424, 0));
	CHECK_EQ(Get<Canvas>(second).Size, vec2(400, 200));
	CHECK_EQ(FailureOf("Interface.Place", With(R"({"Entities": [{"Entity": $1, "Size": [4, 4]}]})", {second})),
		"the Size of a Canvas has to be from 16 to 16384 units");
	// So far away there are no numbers between one unit and the next, and never any free room beside it.
	for (const char* low : {"[1e30, 0]", "[0, -2e6]"})
		CHECK_EQ(FailureOf("Interface.Place",
					 With(R"({"Entities": [{"Entity": $1, "Low": )" + std::string(low) + "}]}", {second})),
			"a Canvas lies at most a million units away from the middle of the paper");
	CHECK(FailureOf("Component.Set",
			  With(R"({"Entities": [$1], "Component": "Canvas", "Values": {"Place": [1e30, 0]}})", {second}))
			  .find("Place") != std::string::npos);
	Do("Interface.Place", R"({"Entities": [{"Entity": $1, "Low": [1e6, 0]}]})", {second});
	const vec2 beside = place(Make(R"({"Kind": "Canvas", "Size": [400, 200]})"));
	CHECK(beside.x >= 1e6f + 400);
}

TEST_CASE_FIXTURE(InterfaceFixture, "Folders keep Canvases together")
{
	const std::string a = Make(R"({"Kind": "Canvas", "Size": [400, 200], "Name": "A"})"),
					  b = Make(R"({"Kind": "Canvas", "Size": [400, 200], "Name": "B"})"),
					  c = Make(R"({"Kind": "Canvas", "Size": [400, 200], "Name": "C"})"),
					  panel = Make(R"({"Kind": "Panel", "Parent": $1})", {a});
	const std::string folder =
		Run("Interface.Wrap", With(R"({"Entities": [$2, $1], "Kind": "Folder", "Name": "Menus"})", {a, b}))
			.Find("Entity")
			->AsString();
	CHECK_EQ(Tree(), "Menus(A(Panel) B) C");
	CHECK_EQ(Get<Canvas>(b).Place, vec2(424, 0));

	// What is made in it lies beside the others that are in it, and past what is in its way.
	const std::string d = Make(R"({"Kind": "Canvas", "Size": [100, 100], "Parent": $1, "Name": "D"})", {folder});
	CHECK_EQ(Tree(), "Menus(A(Panel) B D) C");
	CHECK(Get<Canvas>(d).Place.x >= Get<Canvas>(c).Place.x + 400);

	const std::string inner = Make(R"({"Kind": "Folder", "Parent": $1, "Name": "Inner"})", {folder});
	CHECK_EQ(Tree(), "Menus(A(Panel) B D Inner) C");
	CHECK_EQ(FailureOf("Interface.Wrap", With(R"({"Entities": [$1], "Kind": "Folder"})", {panel})),
		"a Folder keeps Canvases, and \"Panel\" is none");
	CHECK_NE(FailureOf("Interface.Create", With(R"({"Kind": "Folder", "Parent": $1})", {a})).find("is no Folder"),
		std::string::npos);
	CHECK_EQ(Editor->Scene().Has<CanvasFolder>(Find(folder)), true);
	CHECK_NE(Where(panel), "nowhere"); // To the game it is as if there were no folder.
}

TEST_CASE_FIXTURE(InterfaceFixture, "A Canvas is linked to another one with all that takes, in one step")
{
	const auto canvas = [&](const char* name)
	{ return Make(R"({"Kind": "Canvas", "Name": ")" + std::string(name) + "\"}"); };
	const std::string main = canvas("Main"), options = canvas("Options"), hud = canvas("Hud");
	const std::string play = Make(R"({"Kind": "Picture", "Name": "Play", "Parent": $1})", {main}),
					  more = Make(R"({"Kind": "Button", "Name": "More", "Parent": $1})", {main}),
					  back = Make(R"({"Kind": "Button", "Name": "Back", "Parent": $1})", {options});
	Make(R"({"Kind": "Bar", "Parent": $1})", {hud});
	const auto links = [&](const std::string& from)
	{
		std::string out;
		for (const CanvasLink& link : Get<Canvas>(from).Links)
			out += std::format("{}{}{} {}", out.empty() ? "" : ", ",
				link.By ? Editor->Scene().NameOf(Editor->Scene().Find(link.By)) + ": " : "",
				Editor->Scene().NameOf(Editor->Scene().Find(link.To)), ToJson(link.Opens).AsString());
		return out;
	};
	const size_t steps = Run("Edit.History").Find("Done")->AsArray().size();
	const Json made = Run("Interface.Link", With(R"({"From": $1, "To": $2})", {main, options}));
	CHECK_EQ(made.Find("Index")->AsInteger(), 0);
	CHECK_EQ(links(main), "Options InItsPlace");
	CHECK_FALSE(Get<Canvas>(options).IsShown); // It is opened now, and has a button.
	CHECK(Get<Canvas>(options).IsMenu);
	CHECK_EQ(Run("Edit.History").Find("Done")->AsArray().size(), steps + 1);

	Do("Interface.Link", R"({"From": $1, "Index": 0, "By": $2, "Opens": "OnTop"})", {main, more});
	CHECK_EQ(links(main), "More: Options OnTop");
	Do("Interface.Link", R"({"From": $1, "To": $2, "By": $3})", {main, hud, play});
	CHECK_EQ(links(main), "More: Options OnTop, Play: Hud InItsPlace");
	CHECK(Editor->Scene().Has<Button>(Find(play))); // Or nobody could click it.
	CHECK_FALSE(Get<Canvas>(hud).IsShown);
	CHECK_FALSE(Get<Canvas>(hud).IsMenu); // There is something on it, but nothing to press.

	Do("Interface.Link", R"({"From": $1, "To": $2, "By": $3})", {options, main, back});
	CHECK(Get<Canvas>(main).IsShown); // That one leads back.
	CHECK_FALSE(Get<Canvas>(main).IsMenu);

	const auto failure = [&](const char* arguments, const std::vector<std::string>& ids)
	{ return FailureOf("Interface.Link", With(arguments, ids)); };
	CHECK_EQ(failure(R"({"From": $1, "To": $1})", {main}), "a Canvas cannot open itself");
	CHECK_EQ(failure(R"({"From": $1, "To": $2})", {main, play}), "\"Play\" has no Canvas");
	CHECK_EQ(failure(R"({"From": $1, "To": $2, "By": $3})", {main, hud, back}), "\"Back\" does not lie on \"Main\"");
	CHECK_EQ(failure(R"({"From": $1, "Index": 0, "By": $2})", {main, play}),
		"\"Play\" opens \"Hud\" already, and one item opens one Canvas");
	CHECK_EQ(failure(R"({"From": $1, "Index": 2})", {main}), "\"Main\" has no link with the Index 2: its Canvas has 2");
	Do("Interface.Unlink", R"({"From": $1, "Index": 0})", {main});
	CHECK_EQ(links(main), "Play: Hud InItsPlace");
	CHECK_EQ(FailureOf("Interface.Unlink", With(R"({"From": $1, "Index": 1})", {main})),
		"\"Main\" has no link with the Index 1: its Canvas has 1");

	// A copy of a Canvas has buttons of its own, which lead to the same place.
	const std::string copy =
		Run("Entity.Duplicate", With(R"({"Entities": [$1]})", {main})).Find("Entities")->AsArray().at(0).AsString();
	CHECK_EQ(links(copy), "Play: Hud InItsPlace");
	CHECK_NE(Get<Canvas>(copy).Links[0].By, Get<Canvas>(main).Links[0].By);
}

TEST_CASE_FIXTURE(InterfaceFixture, "What a Canvas is for says how it behaves, and a Start Screen comes first")
{
	const auto canvas = [&](const char* name)
	{ return Make(R"({"Kind": "Canvas", "Name": ")" + std::string(name) + "\"}"); };
	const std::string main = canvas("Main"), title = canvas("Title"), hud = canvas("Hud");
	Do("Interface.Use", R"({"Canvases": [$1], "For": "MainMenu"})", {main});
	CHECK_EQ(Tell(main), "MainMenu, shown, a menu, layer 30");

	const std::string before = Text();
	const size_t steps = Run("Edit.History").Find("Done")->AsArray().size();
	const Json made = Run("Interface.Use", With(R"({"Canvases": [$1], "For": "StartScreen"})", {title}));
	CHECK_EQ(Tell(title), "StartScreen, shown, a menu, layer 40");
	CHECK_EQ(Tell(main), "MainMenu, a menu, layer 30");
	CHECK_EQ(Tell(hud), "NotSet, shown, layer 0");
	CHECK_EQ(Run("Edit.History").Find("Done")->AsArray().size(), steps + 1);
	const std::vector<Json>& told = made.Find("Canvases")->AsArray(); // In the scene's order, and those only.
	REQUIRE_EQ(told.size(), 2);
	CHECK_EQ(told[0].Find("Entity")->AsString(), main);
	CHECK_FALSE(told[0].Find("IsShown")->AsBool());
	CHECK_EQ(told[1].Find("Purpose")->AsString(), "StartScreen");
	Run("Edit.Undo");
	CHECK_EQ(Text(), before);
	Run("Edit.Redo");

	Do("Interface.Use", R"({"Canvases": [$1], "For": "MainMenu"})", {hud}); // There is a Start Screen already.
	CHECK_EQ(Tell(hud), "MainMenu, a menu, layer 30");
	Do("Interface.Use", R"({"Canvases": [$1], "For": "PauseMenu"})", {hud});
	CHECK_EQ(Tell(hud), "PauseMenu, a menu, layer 20");
	CHECK_EQ(Tell(main), "MainMenu, a menu, layer 30");
	Do("Interface.Use", R"({"Canvases": [$1, $2], "For": "HeadsUpDisplay"})", {title, hud});
	CHECK_EQ(Tell(title), "HeadsUpDisplay, shown, layer 0");
	CHECK_EQ(Tell(hud), "HeadsUpDisplay, shown, layer 0");
	CHECK_EQ(Tell(main), "MainMenu, shown, a menu, layer 30"); // Nothing comes before it any more.

	Do("Component.Set", R"({"Entities": [$1], "Component": "Canvas", "Values": {"Layer": 7, "IsMenu": true}})", {hud});
	for (const char* purpose : {"Custom", "NotSet"})
	{
		Do("Interface.Use", std::format(R"({{"Canvases": [$1], "For": "{}"}})", purpose), {hud});
		CHECK_EQ(Tell(hud), std::string(purpose) + ", shown, a menu, layer 7");
	}

	const std::string play = Make(R"({"Kind": "Button", "Name": "Play", "Parent": $1})", {main});
	CHECK_EQ(FailureOf("Interface.Use", With(R"({"Canvases": [$1, $2], "For": "Custom"})", {main, play})),
		"\"Play\" has no Canvas");
	CHECK_EQ(FailureOf("Interface.Use", R"({"Canvases": [], "For": "Custom"})"), "Canvases is empty");
	CHECK_NE(FailureOf("Interface.Use", With(R"({"Canvases": [$1], "For": "Pause"})", {main})).find("PauseMenu"),
		std::string::npos);
}

TEST_CASE_FIXTURE(InterfaceFixture, "What a link opens is not there at the beginning, unless it comes before")
{
	const auto canvas = [&](const char* name)
	{ return Make(R"({"Kind": "Canvas", "Name": ")" + std::string(name) + "\"}"); };
	const std::string main = canvas("Main"), pause = canvas("Pause"), hud = canvas("Hud");
	const std::string play = Make(R"({"Kind": "Button", "Parent": $1})", {main}),
					  leave = Make(R"({"Kind": "Button", "Parent": $1})", {pause});
	Do("Interface.Link", R"({"From": $1, "To": $2, "By": $3})", {main, hud, play});
	Do("Interface.Link", R"({"From": $1, "To": $2, "By": $3})", {pause, main, leave});
	Do("Interface.Use", R"({"Canvases": [$1], "For": "HeadsUpDisplay"})", {hud});
	CHECK_EQ(Tell(hud), "HeadsUpDisplay, layer 0"); // It waits for the button.
	Do("Interface.Use", R"({"Canvases": [$1], "For": "MainMenu"})", {main});
	CHECK_EQ(Tell(main), "MainMenu, a menu, layer 30"); // Nobody has said what leads there.
	CHECK_EQ(Tell(hud), "HeadsUpDisplay, layer 0");
	Do("Interface.Use", R"({"Canvases": [$1], "For": "PauseMenu"})", {pause});
	CHECK_EQ(Tell(main), "MainMenu, shown, a menu, layer 30"); // That one leads back.

	// And in the other order.
	const std::string over = canvas("Over"), last = canvas("Last");
	Do("Interface.Use", R"({"Canvases": [$1], "For": "GameOver"})", {over});
	Do("Interface.Link", R"({"From": $1, "To": $2})", {over, main});
	CHECK_EQ(Tell(main), "MainMenu, shown, a menu, layer 30");
	Do("Interface.Use", R"({"Canvases": [$1], "For": "HeadsUpDisplay"})", {last});
	Do("Interface.Link", R"({"From": $1, "To": $2})", {main, last});
	CHECK_EQ(Tell(last), "HeadsUpDisplay, layer 0"); // No menu, although there is nothing on it yet.
}

TEST_CASE_FIXTURE(InterfaceFixture, "Boxes are moved in units of the Canvas, whatever they hold on to")
{
	const std::string panel = Make(R"({"Kind": "Panel", "Low": [1400, 700], "Size": [500, 360]})");
	const std::string bar = Make(R"({"Kind": "Bar", "Parent": $1, "Low": [20, 20], "Size": [460, 30]})", {panel});
	CHECK_EQ(Where(bar), "1420 720 460 30");
	Do("Interface.Place", R"({"Entities": [{"Entity": $1, "Low": [100, 50]}]})", {panel});
	CHECK_EQ(Where(panel), "100 50 500 360");
	CHECK_EQ(AnchorNow(panel), "BottomRight");
	CHECK_EQ(Where(bar), "120 70 460 30");
	Do("Interface.Place", R"({"Entities": [{"Entity": $1, "Low": [130, 60]}], "OnCanvas": true})", {bar});
	CHECK_EQ(Where(bar), "130 60 460 30");
	// Both at once: what is said of the inner one counts, although what is around it moves too.
	Do("Interface.Place",
		R"({"Entities": [{"Entity": $1, "Low": [300, 300]}, {"Entity": $2, "Low": [200, 200], "Size": [600, 400]}], "OnCanvas": true})",
		{bar, panel});
	CHECK_EQ(Where(panel), "200 200 600 400");
	CHECK_EQ(Where(bar).substr(0, 7), "300 300");
	Run("Edit.Undo");
	CHECK_EQ(Where(bar), "130 60 460 30");

	const std::string plain = Create("Plain");
	CHECK_EQ(FailureOf("Interface.Place", With(R"({"Entities": [{"Entity": $1, "Low": [0, 0]}]})", {plain})),
		"\"Plain\" has no Box, so it lies nowhere on a screen");
	CHECK_EQ(FailureOf("Interface.Place", With(R"({"Entities": [{"Entity": $1}, {"Entity": $1}]})", {bar})),
		"\"Bar\" is named twice");
	CHECK_EQ(FailureOf("Interface.Place", With(R"({"Entities": [{"Entity": $1, "Size": [-1, 5]}]})", {bar})),
		"a Box cannot be smaller than nothing");
}

TEST_CASE_FIXTURE(InterfaceFixture, "A text that is given a size no longer has its own")
{
	const std::string text = Make(R"({"Kind": "Text", "Text": "Hello"})");
	CHECK_EQ(Get<Box>(text).Fits, BoxFit::Both);
	const float height = Get<Box>(text).Size.y;
	Do("Interface.Place", R"({"Entities": [{"Entity": $1, "Low": [0, 0]}]})", {text});
	CHECK_EQ(Get<Box>(text).Fits, BoxFit::Both); // Moving it changes nothing about that.
	Do("Interface.Place", R"({"Entities": [{"Entity": $1, "Size": [500, )" + std::format("{}", height) + "]}]}",
		{text});
	CHECK_EQ(Get<Box>(text).Fits, BoxFit::Height); // Only its width was changed.
	Do("Interface.Place", R"({"Entities": [{"Entity": $1, "Size": [500, 300]}]})", {text});
	CHECK_EQ(Get<Box>(text).Fits, BoxFit::Nothing);
	CHECK_EQ(Where(text), "0 0 500 300");
}

TEST_CASE_FIXTURE(InterfaceFixture, "What a Stack lines up is moved by its order only")
{
	const std::string column = Make(R"({"Kind": "Column", "Low": [100, 100], "Size": [300, 400]})");
	const std::string first = Make(R"({"Kind": "Panel", "Parent": $1, "Size": [100, 50]})", {column});
	const std::string second = Make(R"({"Kind": "Panel", "Parent": $1, "Size": [100, 50]})", {column});
	CHECK_EQ(Where(first), "100 100 300 50");
	CHECK_EQ(Where(second), "100 166 300 50");
	CHECK_EQ(FailureOf("Interface.Place", With(R"({"Entities": [{"Entity": $1, "Low": [0, 0]}]})", {second})),
		"\"Panel 2\" lies in the Stack of \"Column\", which decides where it is. Entity.Reparent changes the order");
	CHECK_EQ(FailureOf("Interface.Align", With(R"({"Entities": [$1, $2], "To": "Left"})", {first, second})),
		"\"Panel\" lies in the Stack of \"Column\": its Align and Spread say where it is");
	Do("Interface.Place", R"({"Entities": [{"Entity": $1, "Size": [100, 80]}]})", {first});
	CHECK_EQ(Where(second), "100 196 300 50");
	Do("Entity.Reparent", R"({"Entities": [$1], "Parent": $2, "Index": 0})", {second, column});
	CHECK_EQ(Where(second), "100 100 300 50");
}

TEST_CASE_FIXTURE(InterfaceFixture, "Another anchor leaves a Box where it is, or takes it there")
{
	const std::string panel = Make(R"({"Kind": "Panel", "Low": [20, 30], "Size": [400, 40]})");
	const char* const wide = R"("Width": 2520, "Height": 1080)";
	Do("Interface.Anchor", R"({"Entities": [$1], "Anchor": "BottomRight"})", {panel});
	CHECK_EQ(Where(panel), "20 30 400 40");
	CHECK_EQ(Where(panel, wide), "620 30 400 40");
	Do("Interface.Anchor", R"({"Entities": [$1], "Anchor": "TopEdge"})", {panel});
	CHECK_EQ(Where(panel), "20 30 400 40");
	CHECK_EQ(Where(panel, wide), "20 30 1000 40");
	Do("Interface.Anchor", R"({"Entities": [$1], "Anchor": "BottomRight", "KeepPlace": false})", {panel});
	CHECK_EQ(Where(panel), "1520 1040 400 40");
	Do("Interface.Anchor", R"({"Entities": [$1], "Anchor": "Everything", "KeepPlace": false})", {panel});
	CHECK_EQ(Where(panel), "0 0 1920 1080");
}

TEST_CASE_FIXTURE(InterfaceFixture, "Boxes are put into line and spread")
{
	const std::string a = Make(R"({"Kind": "Panel", "Low": [100, 100], "Size": [100, 50]})");
	const std::string b = Make(R"({"Kind": "Panel", "Low": [130, 200], "Size": [60, 50]})");
	const std::string c = Make(R"({"Kind": "Panel", "Low": [300, 500], "Size": [100, 100]})");
	const auto align = [&](const char* to)
	{ Do("Interface.Align", R"({"Entities": [$1, $2, $3], "To": ")" + std::string(to) + "\"}", {a, b, c}); };
	align("Right");
	CHECK_EQ(Where(a) + ", " + Where(b) + ", " + Where(c), "300 100 100 50, 340 200 60 50, 300 500 100 100");
	align("MiddleX");
	CHECK_EQ(Where(b), "320 200 60 50");
	align("SpreadY"); // From 100 to 600 there are 300 left for the two gaps.
	CHECK_EQ(Where(a) + ", " + Where(b) + ", " + Where(c), "300 100 100 50, 320 300 60 50, 300 500 100 100");
	Do("Interface.Align", R"({"Entities": [$1], "To": "Bottom"})", {a}); // Alone: to the edge of the Canvas.
	CHECK_EQ(Where(a), "300 1030 100 50");
	CHECK_EQ(FailureOf("Interface.Align", With(R"({"Entities": [$1, $2], "To": "SpreadX"})", {a, b})),
		"it takes three or more to spread them");
	CHECK_EQ(FailureOf("Interface.Align", R"({"Entities": [], "To": "Left"})"), "Entities is empty");
}

TEST_CASE_FIXTURE(InterfaceFixture, "A Box goes to the edge of what it lies in, however large that is shown")
{
	const std::string panel = Make(R"({"Kind": "Panel", "Low": [100, 100], "Size": [400, 200]})");
	Do("Component.Set", R"({"Entities": [$1], "Component": "Box", "Values": {"Scale": [0.5, 0.5], "Pivot": [0, 0]}})",
		{panel});
	const std::string item = Make(R"({"Kind": "Panel", "Parent": $1, "Low": [10, 20], "Size": [100, 50]})", {panel});
	Do("Interface.Align", R"({"Entities": [$1], "To": "Right"})", {item});
	CHECK_EQ(Get<Box>(item).Position, vec2(300, 20));
	Do("Interface.Align", R"({"Entities": [$1], "To": "MiddleY"})", {item});
	CHECK_EQ(Get<Box>(item).Position, vec2(300, 75));

	// What holds another one takes it along, also if both are to be put into line with a third.
	const std::string left = Make(R"({"Kind": "Panel", "Low": [0, 500], "Size": [50, 50]})"),
					  outer = Make(R"({"Kind": "Panel", "Low": [200, 600], "Size": [300, 200]})"),
					  inner = Make(R"({"Kind": "Panel", "Parent": $1, "Low": [40, 40], "Size": [100, 50]})", {outer});
	Do("Interface.Align", R"({"Entities": [$1, $2, $3], "To": "Left"})", {inner, outer, left});
	CHECK_EQ(Where(outer) + ", " + Where(inner), "0 600 300 200, 0 640 100 50");
}

TEST_CASE_FIXTURE(InterfaceFixture, "In a Stack only the size that was asked for changes")
{
	const std::string row = Make(R"({"Kind": "Row", "Low": [0, 0], "Size": [300, 100]})");
	Do("Component.Set", R"({"Entities": [$1], "Component": "Stack", "Values": {"Gap": 0}})", {row});
	std::vector<std::string> items;
	for (int i = 0; i < 2; i++)
	{
		items.push_back(Make(R"({"Kind": "Panel", "Parent": $1, "Size": [60, 40]})", {row}));
		Do("Component.Set", R"({"Entities": [$1], "Component": "Box", "Values": {"Grow": 1}})", {items.back()});
	}
	CHECK_EQ(Where(items[0]), "0 30 150 40");
	for (int i = 0; i < 3; i++) // As while it is pulled.
		Do("Interface.Place", R"({"Entities": [{"Entity": $1, "Size": [150, 60]}]})", {items[0]});
	CHECK_EQ(Where(items[0]), "0 20 150 60");
	CHECK_EQ(Get<Box>(items[0]).Size, vec2(60, 60));
	Do("Interface.Anchor", R"({"Entities": [$1], "Anchor": "Middle"})", {items[0]});
	CHECK_EQ(Get<Box>(items[0]).Size, vec2(60, 60));

	// Whoever says how long it is does not want it to take what is left.
	Do("Interface.Place", R"({"Entities": [{"Entity": $1, "Size": [100, 60]}]})", {items[0]});
	CHECK_EQ(Where(items[0]) + ", " + Where(items[1]), "0 20 100 60, 100 30 200 40");
}

TEST_CASE_FIXTURE(InterfaceFixture, "Several are put into something new without moving")
{
	const std::string a = Make(R"({"Kind": "Panel", "Low": [100, 100], "Size": [100, 50], "Name": "A"})");
	const std::string b = Make(R"({"Kind": "Panel", "Low": [100, 300], "Size": [100, 50], "Name": "B"})");
	const std::string c = Make(R"({"Kind": "Panel", "Low": [100, 200], "Size": [100, 50], "Name": "C"})");
	const std::string group =
		Run("Interface.Wrap", With(R"({"Entities": [$2, $1], "Kind": "Panel"})", {a, b})).Find("Entity")->AsString();
	CHECK_EQ(Tree(), "Canvas(Panel(A B) C)");
	CHECK_EQ(Where(group), "76 76 148 298");
	CHECK_EQ(Where(a) + ", " + Where(b), "100 100 100 50, 100 300 100 50");
	Run("Edit.Undo");
	CHECK_EQ(Tree(), "Canvas(A B C)");

	const std::string column = Run("Interface.Wrap", With(R"({"Entities": [$1, $2, $3], "Kind": "Column"})", {a, b, c}))
								   .Find("Entity")
								   ->AsString();
	CHECK_EQ(Tree(), "Canvas(Column(A C B))"); // As they lie there.
	CHECK_EQ(Get<Stack>(column).Gap, 50);
	CHECK_EQ(Where(a) + ", " + Where(c) + ", " + Where(b), "100 100 100 50, 100 200 100 50, 100 300 100 50");
	CHECK_EQ(Where(column), "100 100 100 250");

	const std::string canvas = Editor->Scene().IdOf(Editor->Scene().ChildrenOf(Entity::None)[0]).ToText();
	CHECK_EQ(FailureOf("Interface.Wrap", With(R"({"Entities": [$1, $2]})", {a, column})),
		"\"A\" and \"Column\" do not lie in the same item");
	CHECK_EQ(FailureOf("Interface.Wrap", With(R"({"Entities": [$1], "Kind": "Text"})", {a})),
		"Interface.Wrap makes a Box, a Panel, a Row, a Column or a Folder");
	CHECK_EQ(FailureOf("Interface.Wrap", With(R"({"Entities": [$1]})", {canvas})),
		"\"Canvas\" has no Box, so it lies nowhere on a screen");

	const std::string loose =
		Run("Entity.Create", R"({"Name": "Loose", "Components": {"Box": {}}})").Find("Entity")->AsString();
	CHECK_EQ(FailureOf("Interface.Wrap", With(R"({"Entities": [$1]})", {loose})),
		"\"Loose\" lies at the top, where there is nothing to put them into");

	// On a small Canvas, as for pixel art, there is less room around them.
	const std::string small = Make(R"({"Kind": "Canvas", "Size": [320, 180]})");
	const std::string dot = Make(R"({"Kind": "Panel", "Parent": $1, "Low": [100, 100], "Size": [20, 10]})", {small});
	const std::string frame =
		Run("Interface.Wrap", With(R"({"Entities": [$1], "Kind": "Panel"})", {dot})).Find("Entity")->AsString();
	CHECK_EQ(Get<Box>(frame).Size, vec2(28, 18));
}

TEST_CASE_FIXTURE(InterfaceFixture, "In the tree a Box goes into another one without moving on the screen")
{
	const std::string panel = Make(R"({"Kind": "Panel", "Low": [1000, 500], "Size": [800, 500]})");
	const std::string bar = Make(R"({"Kind": "Bar", "Low": [40, 50], "Size": [300, 30]})");
	const std::string canvas = Editor->Scene().IdOf(Editor->Scene().ChildrenOf(Entity::None)[0]).ToText();
	Do("Entity.Reparent", R"({"Entities": [$1], "Parent": $2})", {bar, panel});
	CHECK_EQ(Where(bar), "40 50 300 30");
	Do("Entity.Reparent", R"({"Entities": [$1], "Parent": $2})", {bar, canvas});
	CHECK_EQ(Where(bar), "40 50 300 30");
	Do("Entity.Reparent", R"({"Entities": [$1], "Parent": $2, "KeepPlace": false})", {bar, panel});
	CHECK_EQ(Where(bar), "1040 550 300 30");
}

TEST_CASE_FIXTURE(InterfaceFixture, "Reading an interface says what does not fit and what is hidden")
{
	const std::string text = Make(R"({"Kind": "Text", "Text": "Far too long for this", "Size": [60, 20]})");
	CHECK_GT(Get<Box>(text).Size.y, 20); // As high as it has to be, until somebody says something else.
	Do("Interface.Place", R"({"Entities": [{"Entity": $1, "Size": [60, 20]}]})", {text});
	const auto read = [&] { return Run("Interface.Read").Find("Canvases")->AsArray().at(0); };
	const Json canvas = read();
	CHECK_EQ(WriteJson(*canvas.Find("Size")), WriteJson(*ReadJson("[1920, 1080]")));
	const Json& box = canvas.Find("Boxes")->AsArray().at(0);
	CHECK_EQ(box.Find("Text")->AsString(), "Far too long for this");
	CHECK_GT(box.Find("Lines")->AsInteger(), 1);
	CHECK(box.Find("TextIsLarger"));
	CHECK_FALSE(box.Find("IsShown"));
	Do("Component.Set", R"({"Entities": [$1], "Component": "Box", "Values": {"IsShown": false}})", {text});
	CHECK_FALSE(read().Find("Boxes")->AsArray().at(0).Find("IsShown")->AsBool());
	const std::string plain = Create("Plain");
	CHECK_EQ(FailureOf("Interface.Read", With(R"({"Canvas": $1})", {plain})), "\"Plain\" has no Canvas");
}

TEST_CASE_FIXTURE(InterfaceFixture, "A button is clicked in the game, by name or by the mouse")
{
	const std::string play = Make(R"({"Kind": "Button", "Low": [100, 100], "Size": [200, 60], "Name": "Play"})");
	const std::string off = Make(R"({"Kind": "Button", "Low": [100, 300], "Size": [200, 60], "Name": "Off"})");
	Do("Component.Set", R"({"Entities": [$1], "Component": "Button", "Values": {"IsEnabled": false}})", {off});
	CHECK_EQ(FailureOf("Play.Click", With(R"({"Entity": $1})", {play})), FailureOf("Play.Step"));
	Run("Play.Start", R"({"Paused": true})");
	CHECK_EQ(WriteJson(*Run("Play.Read").Find("Picture")), WriteJson(*ReadJson("[1280, 720]")));

	Do("Play.Click", R"({"Entity": $1})", {play});
	Run("Play.Step");
	const InterfacePlay& interface = Editor->Game()->Interface();
	const Entity button = Editor->Game()->Content().Find(*EntityId::Parse(play));
	CHECK(interface.WasClicked(button));
	Run("Play.Step");
	CHECK_FALSE(interface.WasClicked(button));

	Run("Play.MovePointer", R"({"Position": [120, 80]})"); // A unit is two thirds of a pixel there.
	Run("Play.Press", R"({"Controls": [{"Control": "MouseLeft", "Value": 1}]})");
	Run("Play.Step");
	CHECK_EQ(interface.Held(), button);
	Run("Play.Press", R"({"Controls": [{"Control": "MouseLeft", "Value": 0}]})");
	Run("Play.Step");
	CHECK(interface.WasClicked(button));

	CHECK_NE(FailureOf("Play.Click", With(R"({"Entity": $1})", {off})), "no error");
	CHECK_NE(
		FailureOf("Play.Click", R"({"Entity": "0123456789abcdef"})").find("there is no entity"), std::string::npos);
	const Json read = Run("Interface.Read");
	CHECK(read.Find("Canvases")->AsArray().at(0).Find("Boxes")->AsArray().at(0).Find("IsHeld"));
}

TEST_SUITE_END();
