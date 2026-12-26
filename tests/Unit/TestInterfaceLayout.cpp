#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Game/EngineTypes.h"
#include "Engine/Interface/InterfaceLayout.h"
#include "Engine/Reflect/Value.h"

#include <doctest/doctest.h>

#include <chrono>
#include <format>

using namespace Engine;

TEST_SUITE_BEGIN("InterfaceLayout");

namespace
{

struct Drawn
{
	Drawn()
		: Content(Registry)
	{
		AddEngineComponents(Registry);
		Top = Content.Create("Canvas");
		Content.Add(Top, Canvas{.Size = {1000, 500}});
	}
	Entity Put(const std::string& name, const Box& box, Entity parent = Entity::None)
	{
		const Entity entity = Content.Create(name, parent == Entity::None ? Top : parent);
		Content.Add(entity, box);
		return entity;
	}
	InterfaceLayout LayOut(vec2 pixels = vec2(1000, 500), const LayoutOptions& options = {})
	{
		return Engine::LayOut(Content, Assets.Kept<TextBook>(), pixels, options);
	}
	// "x y w h" of each in pixels, in the order in which they are drawn.
	std::string Tell(vec2 pixels = vec2(1000, 500))
	{
		std::string out;
		for (const BoxPlace& box : LayOut(pixels).Boxes)
		{
			const vec2 low = box.Place(vec2(0)), size = box.Place(box.Size) - low;
			out += std::format("{} {:g} {:g} {:g} {:g}{}; ", Content.NameOf(box.Source), std::round(low.x * 100) / 100,
				std::round(low.y * 100) / 100, std::round(size.x * 100) / 100, std::round(size.y * 100) / 100,
				box.IsShown ? "" : " hidden");
		}
		return out;
	}

	ComponentRegistry Registry;
	AssetDatabase Assets;
	World Content;
	Entity Top;
};

void CheckNear(vec2 one, vec2 other)
{
	CHECK(one.x == doctest::Approx(other.x).epsilon(0.0001));
	CHECK(one.y == doctest::Approx(other.y).epsilon(0.0001));
}

} // namespace

TEST_CASE("Every anchor holds on to its place, whatever the screen's shape")
{
	for (int i = 0; i < s_BoxAnchorCount; i++)
	{
		const auto anchor = static_cast<BoxAnchor>(i);
		CAPTURE(i);
		CHECK_EQ(AnchorOf(SidesOf(anchor)), anchor);
	}
	const auto place = [](BoxAnchor anchor)
	{
		Drawn stage;
		stage.Put("A", {.Anchor = anchor,
						   .Position = {3, 4},
						   .Size = {100, 50},
						   .Left = 10,
						   .Top = 20,
						   .Right = 30,
						   .Bottom = 40});
		return stage.Tell() + stage.Tell({1500, 500}); // The second one is wider than its Size says.
	};
	CHECK_EQ(place(BoxAnchor::TopLeft), "A 3 4 100 50; A 3 4 100 50; ");
	CHECK_EQ(place(BoxAnchor::Top), "A 453 4 100 50; A 703 4 100 50; ");
	CHECK_EQ(place(BoxAnchor::TopRight), "A 903 4 100 50; A 1403 4 100 50; ");
	CHECK_EQ(place(BoxAnchor::Middle), "A 453 229 100 50; A 703 229 100 50; ");
	CHECK_EQ(place(BoxAnchor::BottomRight), "A 903 454 100 50; A 1403 454 100 50; ");
	CHECK_EQ(place(BoxAnchor::TopEdge), "A 10 4 960 50; A 10 4 1460 50; ");
	CHECK_EQ(place(BoxAnchor::MiddleRow), "A 10 229 960 50; A 10 229 1460 50; ");
	CHECK_EQ(place(BoxAnchor::BottomEdge), "A 10 454 960 50; A 10 454 1460 50; ");
	CHECK_EQ(place(BoxAnchor::LeftEdge), "A 3 20 100 440; A 3 20 100 440; ");
	CHECK_EQ(place(BoxAnchor::MiddleColumn), "A 453 20 100 440; A 703 20 100 440; ");
	CHECK_EQ(place(BoxAnchor::RightEdge), "A 903 20 100 440; A 1403 20 100 440; ");
	CHECK_EQ(place(BoxAnchor::Everything), "A 10 20 960 440; A 10 20 1460 440; ");
}

TEST_CASE("A Canvas always fits as a whole")
{
	Drawn stage;
	stage.Put("A", {.Anchor = BoxAnchor::BottomRight, .Size = {100, 50}});
	CHECK_EQ(stage.Tell({2000, 1000}), "A 1800 900 200 100; ");
	CHECK_EQ(stage.Tell({500, 1000}), "A 450 975 50 25; "); // Higher: there is more room below.
	CHECK_EQ(stage.Tell({250, 100}), "A 230 90 20 10; ");
	CHECK_EQ(stage.LayOut({500, 1000}).Canvases.at(0).Room, vec2(1000, 2000));

	// Whole steps leave more room, and what is too small for one step gets smaller all the same.
	stage.Content.TryGet<Canvas>(stage.Top)->HasWholeSteps = true;
	CHECK_EQ(stage.Tell({2900, 1400}), "A 2700 1300 200 100; ");
	CHECK_EQ(stage.Tell({500, 250}), "A 450 225 50 25; ");
}

TEST_CASE("Boxes in boxes, and what has no Box between them")
{
	Drawn stage;
	const Entity window = stage.Put("Window", {.Anchor = BoxAnchor::Middle, .Size = {400, 200}});
	stage.Put("Close", {.Anchor = BoxAnchor::TopRight, .Position = {-5, 5}, .Size = {20, 20}}, window);
	// Only there to keep things together: what is in it lies in the window.
	const Entity folder = stage.Content.Create("Folder", window);
	stage.Put("Low", {.Anchor = BoxAnchor::BottomLeft, .Size = {20, 20}}, folder);
	CHECK_EQ(stage.Tell(), "Window 300 150 400 200; Close 675 155 20 20; Low 300 330 20 20; ");

	stage.Content.TryGet<Box>(window)->IsShown = false;
	CHECK_EQ(stage.Tell(), "Window 300 150 400 200 hidden; Close 675 155 20 20 hidden; Low 300 330 20 20 hidden; ");
	stage.Content.TryGet<Canvas>(stage.Top)->IsShown = false;
	CHECK_EQ(stage.Tell(), "");
	// Unless it is asked for by name.
	CHECK_EQ(stage.LayOut({1000, 500}, {.Only = stage.Top}).Boxes.size(), 3u);
}

TEST_CASE("Turned, larger, and seen through")
{
	Drawn stage;
	const Entity outer = stage.Put("Outer", {.Position = {100, 100}, .Size = {200, 100}, .Turn = 90, .Opacity = 0.5f});
	const Entity inner = stage.Put("Inner", {.Size = {20, 10}, .Opacity = 0.5f}, outer);
	InterfaceLayout layout = stage.LayOut();
	// About its middle at 200, 150: its upper left corner comes to the upper right one.
	CheckNear(layout.Boxes[0].Place(vec2(0)), {250, 50});
	CheckNear(layout.Boxes[0].Place(vec2(200, 0)), {250, 250});
	CheckNear(layout.Boxes[1].Place(vec2(20, 10)), {240, 70});
	CHECK(layout.Boxes[1].Tint.a == doctest::Approx(0.25f));

	stage.Content.TryGet<Box>(outer)->Turn = 0;
	stage.Content.TryGet<Box>(outer)->Scale = {2, 2};
	stage.Content.TryGet<Box>(outer)->Pivot = {0, 0};
	CHECK_EQ(stage.Tell(), "Outer 100 100 400 200; Inner 100 100 40 20; ");
	CHECK(stage.LayOut().Boxes[0].Place.IsUpright());

	// What lies where.
	stage.Content.TryGet<Box>(outer)->Turn = 90; // To the left of 100 and down.
	layout = stage.LayOut();
	const auto all = [](const BoxPlace&) { return true; };
	const auto at = [&](vec2 pixel)
	{
		const BoxPlace* box = layout.At(pixel, all);
		return box ? stage.Content.NameOf(box->Source) : "";
	};
	CHECK_EQ(at({95, 105}), "Inner");
	CHECK_EQ(at({0, 400}), "Outer");
	CHECK_EQ(at({105, 105}), "");
	CHECK_EQ(at({-105, 105}), "");
	stage.Content.TryGet<Box>(outer)->Scale = {0, 1}; // It is only a line: nothing can be there.
	layout = stage.LayOut();
	CHECK_EQ(at({95, 105}), "");
	static_cast<void>(inner);
}

TEST_CASE("What reaches out of a box that clips is not there")
{
	Drawn stage;
	const Entity window = stage.Put("Window", {.Position = {100, 100}, .Size = {100, 100}, .Clips = true});
	const Entity list = stage.Put("List", {.Position = {0, -50}, .Size = {100, 400}}, window);
	stage.Put("Item", {.Position = {50, 120}, .Size = {200, 50}}, list);
	const InterfaceLayout layout = stage.LayOut();
	CHECK_EQ(layout.Boxes[0].Clip, -1);
	CHECK_EQ(layout.Boxes[1].Clip, 0);
	CHECK_EQ(layout.Boxes[2].Clip, 0);
	const auto isItem = [&](const BoxPlace& box) { return stage.Content.NameOf(box.Source) == "Item"; };
	CHECK(layout.At({160, 180}, isItem));
	CHECK_FALSE(layout.At({220, 180}, isItem));
	CHECK_FALSE(layout.At({160, 210}, isItem));
}

TEST_CASE("Which covers which: layers, then the outliner")
{
	Drawn stage;
	stage.Put("A", {.Size = {10, 10}});
	const Entity other = stage.Content.Create("Other");
	stage.Content.Add(other, Canvas{.Size = {1000, 500}, .Layer = -1});
	stage.Put("B", {.Size = {10, 10}}, other);
	// A Box without a Canvas, as in a prefab that is worked on, lies on a usual one.
	const Entity loose = stage.Content.Create("Loose");
	stage.Content.Add(loose, Box{.Anchor = BoxAnchor::Right, .Size = {192, 108}});
	CHECK_EQ(stage.Tell({960, 540}), "B 0 0 9.6 9.6; A 0 0 9.6 9.6; Loose 864 243 96 54; ");
	// A Canvas below another one is one by itself.
	stage.Content.SetParent(other, stage.Top);
	CHECK_EQ(stage.LayOut().Canvases.size(), 3u);
}

TEST_CASE("A Stack puts one below the other, or side by side")
{
	Drawn stage;
	const Entity stack = stage.Put("S", {.Size = {200, 300}});
	stage.Content.Add(stack, Stack{.Gap = 10, .Padding = {20, 5}});
	const Entity a = stage.Put("A", {.Anchor = BoxAnchor::Middle, .Position = {7, 7}, .Size = {50, 40}}, stack);
	const Entity b = stage.Put("B", {.Size = {80, 20}}, stack);
	CHECK_EQ(stage.Tell(), "S 0 0 200 300; A 20 5 50 40; B 20 55 80 20; ");
	Stack& how = *stage.Content.TryGet<Stack>(stack);
	how.Align = StackAlign::End;
	how.Spread = StackSpread::End;
	CHECK_EQ(stage.Tell(), "S 0 0 200 300; A 130 225 50 40; B 100 275 80 20; ");
	how.Align = StackAlign::Middle;
	how.Spread = StackSpread::Apart;
	CHECK_EQ(stage.Tell(), "S 0 0 200 300; A 75 5 50 40; B 60 275 80 20; ");
	how.Align = StackAlign::Stretched;
	how.Spread = StackSpread::Middle;
	CHECK_EQ(stage.Tell(), "S 0 0 200 300; A 20 115 160 40; B 20 165 160 20; ");
	how.Direction = StackDirection::Row;
	CHECK_EQ(stage.Tell(), "S 0 0 200 300; A 30 5 50 290; B 90 5 80 290; ");

	// They share what is left.
	stage.Content.TryGet<Box>(a)->Grow = 1;
	stage.Content.TryGet<Box>(b)->Grow = 3;
	CHECK_EQ(stage.Tell(), "S 0 0 200 300; A 20 5 55 290; B 85 5 95 290; ");
	// What is not shown takes no room, and what has too little keeps its size.
	stage.Content.TryGet<Box>(b)->IsShown = false;
	CHECK_EQ(stage.LayOut().Boxes[1].Size, vec2(160, 290));
	stage.Content.TryGet<Box>(b)->IsShown = true;
	stage.Content.TryGet<Box>(b)->Size.x = 500;
	CHECK_EQ(stage.LayOut().Boxes[1].Size, vec2(50, 290));
}

TEST_CASE("A Stack with several lines, as large as what is in it")
{
	Drawn stage;
	const Entity bag = stage.Put("Bag", {.Anchor = BoxAnchor::Middle, .Fits = BoxFit::Both});
	stage.Content.Add(bag, Stack{.Direction = StackDirection::Row, .Gap = 4, .Padding = {8, 8}, .PerLine = 3});
	for (int i = 0; i < 5; i++)
		stage.Put(std::to_string(i), {.Size = {40, 40}}, bag);
	// 3 * 40 + 2 * 4 + 16 wide, 2 * 40 + 4 + 16 high.
	CHECK_EQ(stage.Tell(), "Bag 428 200 144 100; 0 436 208 40 40; 1 480 208 40 40; 2 524 208 40 40; 3 436 252 40 40; "
						   "4 480 252 40 40; ");
	// Without anything in it there is only its padding.
	for (const Entity child : std::vector<Entity>(stage.Content.ChildrenOf(bag)))
		stage.Content.Destroy(child);
	CHECK_EQ(stage.Tell(), "Bag 492 242 16 16; ");
}

TEST_CASE("A button that is as large as its text, in a column that is as wide as its widest button")
{
	Drawn stage;
	const Entity menu = stage.Put("Menu", {.Fits = BoxFit::Both});
	stage.Content.Add(menu, Stack{.Gap = 10, .Align = StackAlign::Stretched});
	std::vector<Entity> buttons;
	for (const char* text : {"Go on", "A much longer one"})
	{
		const Entity button = stage.Put(text, {.Fits = BoxFit::Both}, menu);
		stage.Content.Add(button, Stack{.Padding = {20, 10}});
		stage.Content.Add(
			stage.Put("Text", {.Fits = BoxFit::Both}, button), Label{.Text = text, .Size = 20, .LineHeight = 1.5f});
		buttons.push_back(button);
	}
	const InterfaceLayout layout = stage.LayOut();
	const BoxPlace &first = *layout.Find(buttons[0]), &second = *layout.Find(buttons[1]);
	CHECK_EQ(first.Size, second.Size);
	CHECK_EQ(first.Size.y, 50.0f); // 30 for the line, and 10 at each side.
	CHECK_EQ(second.Low.y, 60.0f);
	const BoxPlace& text = layout.Boxes[static_cast<size_t>(&second - layout.Boxes.data()) + 1];
	CHECK_EQ(text.Low, vec2(20, 10));
	CHECK(second.Size.x == doctest::Approx(text.Text->Size.x + 40));
}

TEST_CASE("A text that wraps makes its box higher")
{
	Drawn stage;
	const Entity column = stage.Put("Column", {.Size = {200, 0}, .Fits = BoxFit::Height});
	stage.Content.Add(column, Stack{.Gap = 0, .Align = StackAlign::Stretched});
	const Entity text = stage.Put("Text", {.Fits = BoxFit::Height}, column);
	stage.Content.Add(
		text, Label{.Text = "Some words that need more than one line", .Size = 20, .Wraps = true, .LineHeight = 1.5f});
	const Entity below = stage.Put("Below", {.Size = {10, 10}}, column);
	InterfaceLayout layout = stage.LayOut();
	const size_t lines = layout.Find(text)->Text->Lines.size();
	CHECK(lines >= 2);
	CHECK_EQ(layout.Find(text)->Size, vec2(200, 30.0f * float(lines)));
	CHECK_EQ(layout.Find(below)->Low.y, 30.0f * float(lines));
	CHECK_EQ(layout.Find(column)->Size.y, 30.0f * float(lines) + 10);
	// It breaks at the same words on a screen of another size.
	CHECK_EQ(stage.LayOut({333, 167}).Find(text)->Text->Lines.size(), lines);
}

TEST_CASE("Buttons look as they are used")
{
	Drawn stage;
	const Entity button = stage.Put("B", {.Size = {100, 50}});
	stage.Content.Add(button, Button{.ChosenColor = {2, 2, 2, 1},
								  .PressedColor = {0.5f, 0.5f, 0.5f, 1},
								  .DisabledColor = {1, 1, 1, 0.25f},
								  .ChosenScale = 1.5f,
								  .PressedFrame = 7});
	stage.Content.Add(button, Picture{.Frame = 3});
	const Entity text = stage.Put("T", {.Size = {10, 10}}, button);
	std::unordered_map<Entity, ButtonLook> looks;
	const auto seen = [&] { return stage.LayOut({1000, 500}, {.Looks = &looks}); };
	CHECK_EQ(seen().Boxes[0].Tint, vec4(1));
	looks[button].Chosen = 0.5f;
	CHECK_EQ(seen().Boxes[0].Tint, vec4(1.5f, 1.5f, 1.5f, 1));
	CHECK_EQ(seen().Find(text)->Tint, vec4(1.5f, 1.5f, 1.5f, 1)); // With all that is in it.
	CheckNear(seen().Boxes[0].Place(vec2(0)), {-12.5f, -6.25f});
	CHECK_EQ(seen().Boxes[0].Frame, 3);
	looks[button].Pressed = 1;
	CHECK_EQ(seen().Boxes[0].Tint, vec4(0.5f, 0.5f, 0.5f, 1));
	CHECK_EQ(seen().Boxes[0].Frame, 7);
	// While nobody plays there are no looks, but that it is not enabled is seen.
	stage.Content.TryGet<Button>(button)->IsEnabled = false;
	CHECK_EQ(stage.LayOut().Boxes[0].Tint.a, 0.25f);
}

TEST_CASE("A box that is put somewhere holds on to it as before")
{
	const vec2 room(1000, 500), low(120, 30), size(300, 200);
	for (int i = 0; i < s_BoxAnchorCount; i++)
	{
		CAPTURE(i);
		const Box box = Placed({.Anchor = static_cast<BoxAnchor>(i)}, room, low, size);
		CHECK_EQ(static_cast<int>(box.Anchor), i);
		const auto [atLow, atSize] = RectOf(box, room);
		CHECK_EQ(atLow, low);
		CHECK_EQ(atSize, size);
	}
}

TEST_CASE("A Canvas with nothing on it is there all the same, for its colour")
{
	Drawn stage;
	const InterfaceLayout layout = stage.LayOut({1500, 500});
	REQUIRE_EQ(layout.Canvases.size(), 1u);
	CHECK_EQ(layout.Canvases[0].Count, 0u);
	CheckNear(layout.Canvases[0].Place(layout.Canvases[0].Room), {1500, 500});
	stage.Content.TryGet<Canvas>(stage.Top)->IsShown = false;
	CHECK(stage.LayOut().Canvases.empty());
}

TEST_CASE("Only what is on the paper")
{
	Drawn stage;
	stage.Put("A", {.Position = {10, 20}, .Size = {100, 50}});
	LayoutOptions options{.Only = stage.Top, .Paper = FlatPlace{{0.5f, 0}, {0, 0.5f}, {300, 200}}};
	const InterfaceLayout layout = stage.LayOut({1000, 500}, options);
	CheckNear(layout.Boxes[0].Place(vec2(0)), {305, 210});
	CheckNear(layout.Boxes[0].Place(vec2(100, 50)), {355, 235});
}

TEST_CASE("The components are written and read")
{
	Drawn stage;
	const Entity label = stage.Put("Text", {});
	const auto written = [&](const char* name, const char* fields)
	{
		const Result<void> result = stage.Content.Write(label, name, {1, *ReadJson(fields)});
		return result ? std::string() : result.GetError().Message;
	};
	CHECK_EQ(written("Label", R"({"Text": "Tür", "Size": 20, "Align": "Middle"})"), "");
	CHECK_EQ(stage.Content.TryGet<Label>(label)->Align, TextAlign::Middle);
	CHECK_EQ(written("Box", R"({"Anchor": "Everything", "Left": 5})"), "");
	CHECK_NE(written("Box", R"({"Anchor": "Center"})"), "");
	CHECK_NE(written("Box", R"({"Size": [-1, 0]})"), "");
	CHECK_NE(written("Label", R"({"Size": 0})"), "");
}

TEST_CASE("How long the layout takes" * doctest::skip())
{
	Drawn stage;
	for (int i = 0; i < 50; i++)
	{
		const Entity row = stage.Put("Row", {.Fits = BoxFit::Both});
		stage.Content.Add(row, Stack{.Direction = StackDirection::Row});
		for (int j = 0; j < 10; j++)
		{
			const Entity box = stage.Put("Item", {.Fits = BoxFit::Both}, row);
			stage.Content.Add(box, Picture());
			stage.Content.Add(box, Label{.Text = std::format("Item {}", i * 10 + j)});
		}
	}
	const auto begun = std::chrono::steady_clock::now();
	for (int i = 0; i < 200; i++)
		static_cast<void>(stage.LayOut());
	const double each =
		std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begun).count() / 200;
	MESSAGE(std::format("{} boxes with texts: {:.3f} ms", 550, each));
}

TEST_SUITE_END();
