// An interface that somebody uses, with scripts that hear of it.
#include "Engine/Interface/InterfacePlay.h"
#include "Engine/Render/Components.h"
#include "ScriptFixture.h"

using namespace Engine;

TEST_SUITE_BEGIN("InterfacePlay");

namespace
{

struct Used : Scripted
{
	Used()
	{
		Settings.Input.Actions = {{.Name = "Shoot", .Bindings = {{InputControl::MouseLeft}}},
			{.Name = "Use", .Bindings = {{InputControl::Enter}}},
			{.Name = "Turn", .Kind = ActionKind::Axis, .Bindings = {{InputControl::MouseX}}},
			{.Name = "Walk", .Kind = ActionKind::Axis, .Bindings = {{InputControl::GamepadLeftY}, {InputControl::Up}}}};
	}
	Entity AddCanvas(const std::string& name, const Canvas& canvas = {.Size = {1000, 500}})
	{
		const Entity entity = Scene.Create(name);
		Scene.Add(entity, canvas);
		return entity;
	}
	Entity AddBox(const std::string& name, Entity parent, vec2 at, vec2 size = {100, 50})
	{
		const Entity entity = Scene.Create(name, parent);
		Scene.Add(entity, Box{.Position = at, .Size = size});
		return entity;
	}
	Entity AddButton(const std::string& name, Entity parent, vec2 at, const Button& button = {.FadeSeconds = 0})
	{
		const Entity entity = AddBox(name, parent, at);
		Scene.Add(entity, button);
		return entity;
	}
	void Begin()
	{
		Play();
		Game->Interface().SetPixels({1000, 500});
		Step();
	}
	void Point(vec2 at) { Game->Push({.Pointer = at}); }
	void Send(InputControl control, float value) { Game->Push({control, value}); }
	void Tap(InputControl control)
	{
		Send(control, 1);
		Send(control, 0);
	}
	std::string Clicked() const // Since the last step.
	{
		std::string names;
		for (const Entity button : Game->Interface().Clicks())
			names += Game->Content().NameOf(button) + " ";
		return names;
	}
	std::string Chosen() const
	{
		const Entity chosen = Game->Interface().Chosen();
		return chosen == Entity::None ? "" : Game->Content().NameOf(chosen);
	}
	bool Did(const char* action) const { return Game->Input().Find(action)->WasPressed; }
};

} // namespace

TEST_CASE_FIXTURE(Used, "Who clicks a button does not shoot")
{
	const Entity hud = AddCanvas("Hud");
	AddButton("Buy", hud, {100, 100});
	Begin();
	Point({150, 120});
	Step();
	CHECK_EQ(Chosen(), "Buy");
	CHECK(Game->Interface().IsPointerOver());
	Tap(InputControl::MouseLeft);
	Step();
	CHECK_EQ(Clicked(), "Buy ");
	CHECK_FALSE(Did("Shoot"));
	Step();
	CHECK_EQ(Clicked(), ""); // It is told once.

	// Beside it the click is the game's.
	Point({300, 300});
	Tap(InputControl::MouseLeft);
	Step();
	CHECK_EQ(Clicked(), "");
	CHECK(Did("Shoot"));
	CHECK_EQ(Chosen(), "");
	CHECK_EQ(Game->Input().Pointer(), vec2(300, 300));
}

TEST_CASE_FIXTURE(Used, "A press counts when it is let go on the same button")
{
	const Entity hud = AddCanvas("Hud");
	AddButton("Buy", hud, {100, 100});
	AddButton("Sell", hud, {300, 100});
	Begin();
	Point({150, 120});
	Send(InputControl::MouseLeft, 1);
	Step();
	CHECK_EQ(Game->Content().NameOf(Game->Interface().Held()), "Buy");
	Point({350, 120}); // On to the other one, which does not take it over.
	Step();
	CHECK_EQ(Chosen(), "");
	Send(InputControl::MouseLeft, 0);
	Step();
	CHECK_EQ(Clicked(), "");
	CHECK_EQ(Chosen(), "Sell");
	CHECK_FALSE(Did("Shoot"));

	Point({150, 120});
	Send(InputControl::MouseLeft, 1);
	Point({800, 400});
	Step();
	Point({110, 110}); // Back again.
	Send(InputControl::MouseLeft, 0);
	Step();
	CHECK_EQ(Clicked(), "Buy ");

	// One that began in the game and ends on a button belongs to the game.
	Point({800, 400});
	Send(InputControl::MouseLeft, 1);
	Step();
	CHECK(Did("Shoot"));
	Point({150, 120});
	Send(InputControl::MouseLeft, 0);
	Step();
	CHECK_EQ(Clicked(), "");
	CHECK(Game->Input().Find("Shoot")->WasReleased);
}

TEST_CASE_FIXTURE(Used, "What cannot be clicked: hidden, not enabled, covered")
{
	const Entity hud = AddCanvas("Hud");
	const Entity off = AddButton("Off", hud, {100, 100}, {.IsEnabled = false});
	const Entity hidden = AddButton("Hidden", hud, {300, 100});
	Scene.TryGet<Box>(hidden)->IsShown = false;
	const Entity below = AddButton("Below", hud, {500, 100});
	const Entity window = AddBox("Window", hud, {450, 50}, {300, 300});
	Scene.TryGet<Box>(window)->BlocksPointer = true;
	Begin();
	for (const vec2 at : {vec2(150, 120), vec2(550, 120)})
	{
		Point(at);
		Tap(InputControl::MouseLeft);
		Step();
		CHECK_EQ(Clicked(), "");
		CHECK_FALSE(Did("Shoot")); // But it does not go through them either.
	}
	Point({350, 120});
	Tap(InputControl::MouseLeft);
	Step();
	CHECK(Did("Shoot"));

	const auto refused = [&](Entity ofScene) { return Game->Interface().Click(Playing(ofScene)).GetError().Message; };
	CHECK_EQ(refused(off), "'Off' is not enabled");
	CHECK_EQ(refused(hidden), "'Hidden' cannot be seen: its Box, or one around it, is not shown");
	CHECK_EQ(refused(window), "'Window' has no Button");
	CHECK(Game->Interface().Click(Playing(below))); // Who says its name need not reach it.
	Step();
	CHECK_EQ(Clicked(), "Below ");
	Game->Content().TryGet<Canvas>(Playing(hud))->IsShown = false;
	Step();
	CHECK_EQ(refused(below), "'Below' cannot be seen: it has no Box, or its Canvas is not shown");
}

TEST_CASE_FIXTURE(Used, "A menu is gone through with keys")
{
	const Entity menu = AddCanvas("Menu", {.Size = {1000, 500}, .IsMenu = true});
	AddButton("Title", menu, {700, 0});
	AddButton("Start", menu, {100, 100}, {.IsFirst = true, .FadeSeconds = 0});
	AddButton("Off", menu, {100, 160}, {.IsEnabled = false});
	AddButton("Quit", menu, {100, 220});
	AddButton("Help", menu, {300, 230});
	Begin();
	CHECK_EQ(Chosen(), ""); // Nobody has touched a key yet.
	Tap(InputControl::Down);
	Step();
	CHECK_EQ(Chosen(), "Start"); // The first key only shows where one is.
	const auto go = [&](InputControl control)
	{
		Tap(control);
		Step();
		return Chosen();
	};
	CHECK_EQ(go(InputControl::Down), "Quit");  // Past the one that is not enabled.
	CHECK_EQ(go(InputControl::Down), "Start"); // And round.
	CHECK_EQ(go(InputControl::GamepadDown), "Quit");
	CHECK_EQ(go(InputControl::Right), "Help");
	CHECK_EQ(go(InputControl::Up), "Start"); // It is nearer than what lies farther to the side.
	CHECK_EQ(go(InputControl::Up), "Title");
	CHECK_EQ(go(InputControl::Left), "Start");
	CHECK_EQ(go(InputControl::Tab), "Quit"); // In the order of the outliner.
	Send(InputControl::LeftShift, 1);
	CHECK_EQ(go(InputControl::Tab), "Start");
	Send(InputControl::LeftShift, 0);

	for (const InputControl control : {InputControl::Enter, InputControl::Space, InputControl::GamepadSouth})
	{
		Tap(control);
		Step();
		CHECK_EQ(Clicked(), "Start ");
		CHECK_FALSE(Did("Use"));
	}
	// The mouse takes over when it is moved, not by lying there.
	Point({150, 230});
	Step();
	CHECK_EQ(Chosen(), "Start");
	Point({150, 231});
	Step();
	CHECK_EQ(Chosen(), "Quit");
}

TEST_CASE_FIXTURE(Used, "An arrow or a stick that is held goes on")
{
	const Entity menu = AddCanvas("Menu", {.Size = {1000, 500}, .IsMenu = true});
	for (int i = 0; i < 6; i++)
		AddButton(std::to_string(i), menu, {100, 60.0f * float(i)});
	Begin();
	Tap(InputControl::Down);
	Send(InputControl::Down, 1);
	Step();
	CHECK_EQ(Chosen(), "1");
	Step(20); // A third of a second.
	CHECK_EQ(Chosen(), "1");
	Step(8);
	CHECK_EQ(Chosen(), "2");
	Step(7);
	CHECK_EQ(Chosen(), "3");
	Send(InputControl::Down, 0);
	Step(60);
	CHECK_EQ(Chosen(), "3");

	Send(InputControl::GamepadLeftY, 0.3f); // Not far enough.
	Step();
	CHECK_EQ(Chosen(), "3");
	Send(InputControl::GamepadLeftY, 0.8f); // Up.
	Step();
	CHECK_EQ(Chosen(), "2");
	Send(InputControl::GamepadLeftY, 0.55f); // It trembles.
	Send(InputControl::GamepadLeftY, 0.7f);
	Step();
	CHECK_EQ(Chosen(), "2");
	Send(InputControl::GamepadLeftY, 0);
	Step(60);
	CHECK_EQ(Chosen(), "2");
	CHECK_EQ(Game->Input().Find("Walk")->Value.x, 0.0f); // Nobody has walked meanwhile.
}

TEST_CASE_FIXTURE(Used, "What a menu keeps for itself, and what not")
{
	const Entity hud = AddCanvas("Hud");
	AddButton("Buy", hud, {100, 100});
	const Entity menu = AddCanvas("Menu", {.Size = {1000, 500}, .Layer = 1, .IsShown = false, .IsMenu = true});
	AddButton("Go on", menu, {500, 100});
	Settings.Input.Actions.push_back({.Name = "Menu", .Bindings = {{InputControl::Escape}}});
	Begin();
	Tap(InputControl::Enter);
	Send(InputControl::MouseX, 5);
	Step();
	CHECK(Did("Use"));
	CHECK_EQ(Game->Input().Find("Turn")->Value.x, 5.0f);

	Tap(InputControl::Escape);
	Step();
	CHECK(Did("Menu"));
	Game->Content().TryGet<Canvas>(Playing(menu))->IsShown = true;
	Step();
	CHECK_EQ(Chosen(), "Go on"); // Whoever has pressed a key last finds something chosen.
	Point({150, 120});
	Tap(InputControl::MouseLeft);
	Send(InputControl::MouseX, 5);
	Send(InputControl::Up, 1);
	Step();
	CHECK_EQ(Clicked(), ""); // The one below is not to be reached.
	CHECK_FALSE(Did("Shoot"));
	CHECK_EQ(Game->Input().Find("Turn")->Value.x, 0.0f);
	CHECK_FALSE(Did("Walk"));
	CHECK_EQ(Game->Interface().Click(Playing(Scene.ChildrenOf(hud)[0])).GetError().Message,
		"'Buy' cannot be clicked while the menu 'Menu' is shown");
	Tap(InputControl::Escape);
	Step();
	CHECK(Did("Menu")); // Or nobody could close it.

	// A key that went down in the menu comes up in it, also if it was closed meanwhile.
	Send(InputControl::Enter, 1);
	Game->Content().TryGet<Canvas>(Playing(menu))->IsShown = false;
	Step();
	Send(InputControl::Enter, 0);
	Step();
	CHECK_EQ(Clicked(), "");
	CHECK_FALSE(Game->Input().Find("Use")->WasReleased);
}

TEST_CASE_FIXTURE(Used, "A stick that is let go in a menu is let go in the game, and the other way round")
{
	const Entity menu = AddCanvas("Menu", {.Size = {1000, 500}, .IsShown = false, .IsMenu = true});
	AddButton("Left", menu, {100, 100});
	AddButton("Right", menu, {500, 100});
	Begin();
	const auto show = [&](bool isShown)
	{
		Game->Content().TryGet<Canvas>(Playing(menu))->IsShown = isShown;
		Step();
	};
	const auto walk = [&] { return Game->Input().Find("Walk")->Value.x; };
	Send(InputControl::GamepadLeftY, 0.9f);
	Step();
	const float fast = walk();
	CHECK(fast > 0.5f);
	show(true);
	Send(InputControl::GamepadLeftY, 0);
	Step();
	CHECK_EQ(walk(), 0.0f); // Or whoever plays would walk on when the menu is closed.
	Send(InputControl::GamepadLeftY, 0.9f);
	Step();
	CHECK_EQ(walk(), 0.0f); // That is the menu's.
	Send(InputControl::GamepadLeftY, 0);

	Send(InputControl::GamepadLeftX, 1);
	Step();
	CHECK_EQ(Chosen(), "Right");
	show(false);
	Send(InputControl::GamepadLeftX, 0);
	Step();
	show(true);
	REQUIRE(Game->Interface().Choose(Playing(Scene.ChildrenOf(menu)[0])));
	Send(InputControl::GamepadLeftY, 0.1f); // It trembles, but it points nowhere.
	Step();
	CHECK_EQ(Chosen(), "Left");
}

TEST_CASE_FIXTURE(Used, "What changes within a step counts at once")
{
	const Entity hud = AddCanvas("Hud");
	const Entity buy = AddButton("Buy", hud, {100, 100}), sell = AddButton("Sell", hud, {300, 100});
	const Entity menu = AddCanvas("Menu", {.Size = {1000, 500}, .Layer = 1, .IsShown = false});
	const Entity on = AddButton("Go on", menu, {500, 100});
	Begin();
	InterfacePlay& play = Game->Interface();
	World& world = Game->Content();
	CHECK(play.Choose(Playing(buy)));
	CHECK_FALSE(play.Choose(Playing(on)));
	world.TryGet<Canvas>(Playing(menu))->IsShown = true;
	CHECK(play.Choose(Playing(on)));
	world.TryGet<Button>(Playing(sell))->IsEnabled = false;
	CHECK_EQ(play.Click(Playing(sell)).GetError().Message, "'Sell' is not enabled");

	// What is gone is not looked at any more, whoever asks.
	world.Remove<Button>(Playing(buy));
	CHECK_EQ(play.Layout().Find(Playing(buy))->Pressable, nullptr);
	world.Destroy(Playing(menu));
	CHECK_EQ(play.Layout().Canvases.size(), 1u);
	CHECK_FALSE(play.Choose(Playing(buy)));
}

TEST_CASE_FIXTURE(Used, "Buttons fade from one look to another")
{
	const Entity hud = AddCanvas("Hud");
	const Entity button = AddButton("Buy", hud, {100, 100}, {.ChosenColor = {2, 1, 1, 1}, .FadeSeconds = 0.1f});
	Begin();
	const auto red = [&] { return Game->Interface().Layout().Find(Playing(button))->Tint.r; };
	CHECK_EQ(red(), 1.0f);
	Point({150, 120});
	Step(3);
	CHECK(red() == doctest::Approx(1.5f));
	Step(5);
	CHECK_EQ(red(), 2.0f);
}

TEST_CASE_FIXTURE(Used, "A button that goes away while it is held")
{
	const Entity hud = AddCanvas("Hud");
	const Entity button = AddButton("Buy", hud, {100, 100});
	Begin();
	Point({150, 120});
	Send(InputControl::MouseLeft, 1);
	Step();
	Game->Content().Destroy(Playing(button));
	Step();
	Send(InputControl::MouseLeft, 0);
	Step();
	CHECK_EQ(Clicked(), "");
	CHECK_EQ(Chosen(), "");
	CHECK_FALSE(Game->Interface().Click(Playing(hud)));
}

TEST_CASE_FIXTURE(Used, "Scripts hear of a click on its button and above it")
{
	const Entity menu = AddCanvas("Menu");
	const Entity button = AddButton("Start", menu, {100, 100});
	Scene.Add(button, Scripts{{{.Script = Write("Press", R"(
		local Press = {}
		function Press:OnClick(button) Shared.Own = button == self.Entity end
		return Press)")}}});
	Scene.Add(menu, Scripts{{{.Script = Write("Menu", R"(
		local Menu = {}
		function Menu:OnClick(button) Shared.Names = (Shared.Names or "") .. button.Name .. " " end
		function Menu:FixedUpdate()
			if self.Entity:Find("Start").Button:WasClicked() then Shared.Asked = Game.Step() end
		end
		return Menu)")}}});
	Begin();
	Point({150, 120});
	Send(InputControl::MouseLeft, 1);
	Step();
	CHECK(Run("return World.Find('Start').Button:IsHeld()").AsBool());
	Send(InputControl::MouseLeft, 0);
	Step();
	ExpectNoProblems();
	CHECK_EQ(Run("return Shared.Names").AsString(), "Start ");
	CHECK(Run("return Shared.Own").AsBool());
	CHECK_EQ(Run("return Shared.Asked == Game.Step()").AsBool(), true);
	CHECK(Run("return World.Find('Start').Button:IsChosen()").AsBool());
}

TEST_CASE_FIXTURE(Used, "Scripts from before may still say Screen")
{
	AddCanvas("Menu", {.Size = {1000, 500}, .IsShown = false});
	Begin();
	CHECK_FALSE(Run("return World.Find('Menu').Canvas.IsShown").AsBool());
	Run("World.Find('Menu').Screen.IsShown = true");
	CHECK(Run("return World.Find('Menu').Canvas.IsShown").AsBool());
	ExpectNoProblems();
}

TEST_CASE_FIXTURE(Used, "What scripts can ask")
{
	const Entity hud = AddCanvas("Hud");
	const Entity slider = AddBox("Slider", hud, {200, 100}, {400, 20});
	AddButton("Buy", hud, {100, 300});
	const Entity camera = Put("Camera", {});
	Scene.Add(camera, Camera());
	Scene.TryGet<Transform>(camera)->Position = {0, 0, 10};
	Begin();
	Game->Interface().SetPixels({2000, 1000});
	const auto asked = [&](const std::string& line) { return Run("return tostring(" + line + ")").AsString(); };
	CHECK_EQ(asked("Interface.Pixels()"), "(2000, 1000)");
	CHECK_EQ(asked("Interface.SizeOf(World.Find('Slider'))"), "(400, 20)");
	CHECK_EQ(asked("Interface.SizeOf(World.Find('Hud'))"), "(1000, 500)");
	CHECK_EQ(asked("Interface.FromPixels(Vec2(600, 220), World.Find('Slider'))"), "(100, 10)");
	CHECK_EQ(asked("Interface.FromPixels(Vec2(600, 220), World.Find('Hud'))"), "(300, 110)");
	CHECK_EQ(asked("Interface.At(Vec2(600, 220)).Name"), "Slider");
	CHECK_EQ(asked("Interface.At(Vec2(0, 0)) == nil"), "true");
	// What is straight ahead is in the middle, and what is behind the camera nowhere.
	CHECK_EQ(asked("Interface.FromWorld(Vec3(0, 0, 0), World.Find('Hud'))"), "(500, 250)");
	CHECK_EQ(asked("Interface.FromWorld(Vec3(0, 1, 0), World.Find('Hud')).y < 250"), "true");
	CHECK_EQ(asked("Interface.FromWorld(Vec3(0, 0, 20), World.Find('Hud')) == nil"), "true");
	CHECK_EQ(asked("Interface.Chosen() == nil"), "true");
	CHECK_EQ(asked("Interface.Choose(World.Find('Buy'))"), "true");
	CHECK_EQ(asked("Interface.Chosen().Name"), "Buy");
	CHECK_EQ(asked("Interface.Choose(World.Find('Slider'))"), "false");
	CHECK_EQ(asked("Interface.IsPointerOver()"), "false");
	CHECK_CONTAINS(Refuse("Interface.SizeOf(World.Find('Camera'))"), "'Camera' has neither a Canvas nor a Box");
	static_cast<void>(slider);
}

TEST_CASE_FIXTURE(Used, "The same clicks give the same game")
{
	const Entity hud = AddCanvas("Hud");
	AddButton("Buy", hud, {100, 100});
	const auto play = [&]
	{
		Begin();
		std::string told;
		for (int i = 0; i < 40; i++)
		{
			Point({140 + i, 120});
			if (i % 7 == 0)
				Tap(InputControl::MouseLeft);
			Step();
			told += Clicked() + Chosen() + ";";
		}
		return told;
	};
	const std::string first = play();
	CHECK_EQ(first, play());
	CHECK(first.find("Buy Buy;") != std::string::npos);
}

TEST_SUITE_END();
