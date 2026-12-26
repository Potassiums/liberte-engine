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

TEST_CASE_FIXTURE(Used, "Only the pad that pressed a menu button can release it, and unplugging cancels it")
{
	Settings.Input.Players = 2;
	const Entity menu = AddCanvas("Menu", {.Size = {1000, 500}, .IsMenu = true});
	AddButton("Buy", menu, {100, 100}, {.IsFirst = true});
	Begin();
	const std::array<GamepadInfo, 2> pads = {{{3, "One", {}}, {4, "Two", {}}}};
	Game->SetGamepads(pads);
	Tap(InputControl::Down);
	Step();
	Game->Push({InputControl::GamepadSouth, 1, {}, 3});
	Game->Push({InputControl::GamepadSouth, 0, {}, 4});
	Step();
	CHECK(Clicked().empty());
	CHECK(Game->Interface().Held() != Entity::None);
	Game->SetGamepads(std::span(pads).last(1));
	Step();
	CHECK(Game->Interface().Held() == Entity::None);
	CHECK(Clicked().empty());
}

TEST_CASE_FIXTURE(Used, "Capture runs before menu navigation, and the game sees the next press only")
{
	Settings.Input.Actions.push_back({.Name = "Hit",
		.Bindings = {{InputControl::GamepadWest}},
		.Rules = {.BlockedCategories = {InputCategory::GamepadDPad}}});
	const Entity menu = AddCanvas("Menu", {.Size = {1000, 500}, .IsMenu = true});
	AddButton("First", menu, {100, 100}, {.IsFirst = true});
	AddButton("Second", menu, {500, 100});
	Begin();
	Tap(InputControl::Down);
	Step();
	REQUIRE(Game->Input().Begin({.Action = "Hit", .Binding = "GamepadWest"}));
	Tap(InputControl::GamepadRight);
	Step();
	CHECK(Game->Input().State().Status == "InvalidInput");
	CHECK(Chosen() == "First");
	Tap(InputControl::GamepadSouth);
	Step();
	CHECK(Game->Input().State().Status == "Completed");
	CHECK_FALSE(Did("Hit"));
	CHECK(Clicked().empty());
	Game->Content().TryGet<Canvas>(Playing(menu))->IsShown = false;
	Step();
	Tap(InputControl::GamepadSouth);
	Step();
	CHECK(Did("Hit"));
}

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

namespace
{

// A main menu that leads to its options, those to the sound, and that back to both.
struct Linked : Used
{
	Linked()
	{
		Settings.Input.Actions.push_back({.Name = "Menu", .Bindings = {{InputControl::Escape}}});
		Sound = AddMenu("Sound"); // In the outliner the first one lies below the others.
		Main = AddMenu("Main", true);
		Options = AddMenu("Options");
		AddButton("Begin", Main, {100, 100});
		Link(Main, "Options...", Options);
		Link(Options, "Sound...", Sound);
		Link(Options, "Back", Main);
		Link(Sound, "Home", Main);
		Link(Sound, "Up", Options);
	}
	Entity AddMenu(const char* name, bool isShown = false)
	{
		return AddCanvas(name, {.Size = {1000, 500}, .IsShown = isShown, .IsMenu = true});
	}
	// With a button below those it has.
	void Link(Entity from, const char* name, Entity to, CanvasOpening opens = CanvasOpening::InItsPlace)
	{
		const float y = 100 + 100 * float(Scene.ChildrenOf(from).size());
		const Entity button = AddButton(name, from, {100, y});
		Scene.TryGet<Canvas>(from)->Links.push_back({Scene.IdOf(to), Scene.IdOf(button), opens});
	}
	void ClickOn(const char* name)
	{
		for (const Entity entity : Scene.InOrder())
			if (Scene.NameOf(entity) == name)
				REQUIRE_FALSE(FailureOf(Game->Interface().Click(Playing(entity))));
		Step();
	}
	static bool FailureOf(const Result<void>& result) { return !result.IsOk(); }
	std::string Shown() const
	{
		std::string names;
		for (const CanvasPlace& canvas : Game->Interface().Layout().Canvases) // The one on top at the end.
			names += (names.empty() ? "" : " ") + Game->Content().NameOf(canvas.Source);
		return names;
	}

	Entity Main{}, Options{}, Sound{};
};

} // namespace

TEST_CASE_FIXTURE(Linked, "A button opens the Canvas that it is linked to, and another one leads back")
{
	Begin();
	CHECK_EQ(Shown(), "Main");
	ClickOn("Begin"); // It leads nowhere.
	CHECK_EQ(Shown(), "Main");
	ClickOn("Options...");
	CHECK_EQ(Shown(), "Options");
	CHECK_EQ(Clicked(), "Options... "); // Scripts hear of it as of any other.
	ClickOn("Sound...");
	CHECK_EQ(Shown(), "Sound");
	ClickOn("Up");
	CHECK_EQ(Shown(), "Options");
	ClickOn("Sound...");
	ClickOn("Home"); // Over both of them at once.
	CHECK_EQ(Shown(), "Main");
	CHECK_FALSE(Game->Interface().CanGoBack());
}

TEST_CASE_FIXTURE(Linked, "Esc and a gamepad go back what links have opened, and are the game's again after that")
{
	Begin();
	Tap(InputControl::Escape);
	Step();
	CHECK(Did("Menu"));
	Tap(InputControl::Enter); // Whoever uses keys finds the first one chosen.
	Step();
	Tap(InputControl::Down);
	Tap(InputControl::Enter);
	Step();
	CHECK_EQ(Shown(), "Options");
	CHECK_EQ(Chosen(), "Sound...");
	Tap(InputControl::Down);
	Tap(InputControl::Up);
	Tap(InputControl::Enter);
	Step();
	CHECK_EQ(Shown(), "Sound");
	CHECK(Game->Interface().CanGoBack());
	Send(InputControl::Escape, 1);
	Step();
	CHECK_FALSE(Did("Menu"));
	CHECK_EQ(Shown(), "Options");
	Send(InputControl::Escape, 0);
	Step();
	CHECK_EQ(Shown(), "Options"); // One press is one step back.
	Tap(InputControl::GamepadEast);
	Step();
	CHECK_EQ(Shown(), "Main");
	CHECK_EQ(Chosen(), "Options..."); // Where one was.
	Tap(InputControl::Escape);
	Step();
	CHECK(Did("Menu"));
}

TEST_CASE_FIXTURE(Linked, "A Canvas opens on top of the one that leads there, wherever they lie in the outliner")
{
	Scene.TryGet<Canvas>(Main)->Layer = 3;
	Scene.TryGet<Canvas>(Main)->Links[0].Opens = CanvasOpening::OnTop;
	Scene.TryGet<Canvas>(Options)->Links[0].Opens = CanvasOpening::OnTop;
	Begin();
	ClickOn("Options...");
	CHECK_EQ(Shown(), "Main Options");
	ClickOn("Sound...");
	CHECK_EQ(Shown(), "Main Options Sound");
	CHECK_EQ(Game->Interface().Click(Playing(Scene.ChildrenOf(Main)[0])).GetError().Message,
		"'Begin' cannot be clicked while the menu 'Sound' is shown");
	ClickOn("Home");
	CHECK_EQ(Shown(), "Main");
	CHECK_EQ(Game->Content().TryGet<Canvas>(Playing(Options))->Layer, 0);
}

TEST_CASE_FIXTURE(Linked, "What scripts hide is not open any more, and links that lead nowhere do nothing")
{
	const Entity hud = AddCanvas("Hud", {.Size = {1000, 500}, .IsShown = false});
	Link(Main, "Play", hud);
	Link(Main, "Nowhere", Options);
	Scene.TryGet<Canvas>(Main)->Links.back().To = {123};
	Begin();
	const auto show = [&](Entity canvas, bool isShown)
	{ Game->Content().TryGet<Canvas>(Playing(canvas))->IsShown = isShown; };
	ClickOn("Nowhere");
	CHECK_EQ(Shown(), "Main");
	ClickOn("Options...");
	ClickOn("Sound...");
	show(Sound, false);
	Step();
	CHECK_FALSE(Game->Interface().CanGoBack());
	show(Main, true);
	Step();
	ClickOn("Options..."); // From the beginning.
	CHECK_EQ(Shown(), "Options");
	Game->Content().Destroy(Playing(Options));
	Step();
	CHECK_FALSE(Game->Interface().CanGoBack());
	show(Main, true);
	Step();
	ClickOn("Play");
	CHECK_EQ(Shown(), "Hud");
	Tap(InputControl::Escape); // No menu: whoever plays wants something else with that key.
	Step();
	CHECK(Did("Menu"));
	CHECK_EQ(Shown(), "Hud");
}

TEST_CASE_FIXTURE(Linked, "Clicks and Esc that come in one step count until their Canvas is closed")
{
	Link(Main, "Sound at once", Sound);
	Begin();
	ClickOn("Options...");
	const Entity back = Playing(Scene.ChildrenOf(Options)[1]);
	REQUIRE_EQ(Scene.NameOf(Scene.ChildrenOf(Options)[1]), "Back");
	REQUIRE(Game->Interface().Click(back).IsOk());
	REQUIRE(Game->Interface().Click(back).IsOk());
	Step();
	CHECK_EQ(Shown(), "Main");
	CHECK_FALSE(Game->Interface().CanGoBack()); // Else Esc would open the options.
	CHECK_EQ(Game->Content().TryGet<Canvas>(Playing(Main))->Layer, 0);

	for (const size_t button : {1u, 2u})
		REQUIRE(Game->Interface().Click(Playing(Scene.ChildrenOf(Main)[button])).IsOk());
	Step();
	CHECK_EQ(Shown(), "Options");
}

namespace
{

// The same menus in a game that is under way: a stone falls, and a Pause Menu leads to the options and to the game.
struct Pausing : Linked
{
	Pausing()
	{
		Settings.Input.Actions.back().Bindings.push_back({InputControl::GamepadStart}); // Of "Menu".
		Scene.TryGet<Canvas>(Main)->IsShown = false;
		const std::vector<ScriptUse> counts = {{.Script = Write("Counter", R"(
			local Counter = {}
			function Counter:Create()
				self.Fixed, self.Updates, self.Beats, self.Touches = 0, 0, 0, 0
				self:Every(0.1, function() self.Beats = self.Beats + 1 end)
			end
			function Counter:FixedUpdate() self.Fixed = self.Fixed + 1 end
			function Counter:Update() self.Updates = self.Updates + 1 end
			function Counter:OnTouch() self.Touches = self.Touches + 1 end
			function Counter:OnClick(button) self.Clicked = button.Name end
			return Counter)")}};
		Hud = AddCanvas("Hud", {.Size = {1000, 500}, .Purpose = CanvasPurpose::HeadsUpDisplay, .Layer = 2});
		Scene.Add(Hud, Scripts{counts});
		Pause = AddCanvas("Pause", {.Size = {1000, 500}, .Purpose = CanvasPurpose::PauseMenu, .IsShown = false});
		Scene.Add(Pause, Scripts{counts});
		Link(Pause, "Resume", Hud);
		Link(Pause, "Settings...", Options);
		Stone = Put("Stone", counts);
		Scene.Add(Stone, Collider{.Shape = ColliderShape::Sphere});
		Scene.Add(Stone, Body{});
	}
	void Press(InputControl control)
	{
		Tap(control);
		Step();
	}
	bool IsPaused() const { return Game->Interface().IsPaused(); }
	int LayerOf(Entity canvas) const { return Game->Content().TryGet<Canvas>(Playing(canvas))->Layer; }
	float Height() const { return Game->Content().TryGet<Transform>(Playing(Stone))->Position.y; }
	std::string Counted(Entity entity) // How often FixedUpdate, Update and the timer came.
	{
		return Run("self.Fixed .. ' ' .. self.Updates .. ' ' .. self.Beats", entity).AsString();
	}

	Entity Hud{}, Pause{}, Stone{};
};

} // namespace

TEST_CASE_FIXTURE(Pausing, "Esc and a gamepad open the Pause Menu and close it, and the game does not hear of it")
{
	AddCanvas("Second", {.Size = {1000, 500}, .Purpose = CanvasPurpose::PauseMenu, .IsShown = false});
	Begin();
	CHECK_EQ(Shown(), "Hud");
	CHECK(Game->Interface().TakesEscape());
	Send(InputControl::Escape, 1);
	Step();
	CHECK_EQ(Shown(), "Hud Pause"); // On top, although its Layer is a lower one.
	CHECK(IsPaused());
	CHECK_FALSE(Did("Menu"));
	CHECK_EQ(Chosen(), "Resume");
	Send(InputControl::Escape, 0);
	Step();
	CHECK_EQ(Shown(), "Hud Pause");
	CHECK_FALSE(Game->Input().Find("Menu")->WasReleased);
	CHECK(Game->Interface().TakesEscape());
	Press(InputControl::Escape);
	CHECK_EQ(Shown(), "Hud");
	CHECK_FALSE(IsPaused());
	CHECK_FALSE(Did("Menu"));
	CHECK_EQ(LayerOf(Pause), 0);

	for (const InputControl control : {InputControl::GamepadStart, InputControl::GamepadEast})
	{
		Press(InputControl::GamepadStart);
		CHECK_EQ(Shown(), "Hud Pause");
		CHECK_FALSE(Did("Menu"));
		Press(control);
		CHECK_EQ(Shown(), "Hud");
		CHECK_FALSE(Did("Menu"));
	}
}

TEST_CASE_FIXTURE(Pausing, "Esc is the game's without a Pause Menu, and while another menu is open")
{
	Scene.TryGet<Canvas>(Main)->IsShown = true;
	Begin();
	CHECK_FALSE(Game->Interface().TakesEscape());
	for (const InputControl control : {InputControl::Escape, InputControl::GamepadStart})
	{
		Press(control);
		CHECK(Did("Menu"));
		CHECK_EQ(Shown(), "Main Hud");
	}
	ClickOn("Options...");
	CHECK_EQ(Shown(), "Options Hud");
	Press(InputControl::GamepadStart);
	CHECK(Did("Menu"));
	Press(InputControl::Escape); // Back, as ever.
	CHECK_EQ(Shown(), "Main Hud");
	CHECK_FALSE(IsPaused());

	Scene.TryGet<Canvas>(Main)->IsShown = false;
	Scene.TryGet<Canvas>(Pause)->Purpose = CanvasPurpose::NotSet;
	Begin();
	CHECK_FALSE(Game->Interface().TakesEscape());
	Press(InputControl::Escape);
	CHECK(Did("Menu"));
	CHECK_EQ(Shown(), "Hud");
}

TEST_CASE_FIXTURE(Pausing, "The game stands still behind a Pause Menu, and the menu does not")
{
	Begin();
	Step(5);
	const float height = Height();
	CHECK(height < 0);
	CHECK_EQ(Counted(Stone), "6 6 0");
	CHECK_EQ(Counted(Pause), "6 6 0");
	Tap(InputControl::Escape);
	Step(30);
	CHECK_EQ(Height(), height);
	CHECK_EQ(Counted(Stone), "6 6 0");
	CHECK_EQ(Counted(Hud), "6 6 0"); // It may count down the time that is left.
	CHECK_EQ(Counted(Pause), "36 36 5");
	CHECK_EQ(Run("Game.Step()"), Json(6));
	CHECK(Run("Game.IsPaused()").AsBool());
	CHECK_EQ(Game->Seconds(), doctest::Approx(0.1));
	CHECK_EQ(Game->StepCount(), 36);
	ClickOn("Settings...");
	CHECK_EQ(Run("self.Clicked", Pause), Json("Settings...")); // Although it is not shown any more.
	Press(InputControl::Escape);
	Tap(InputControl::Escape);
	Step(5);
	CHECK_EQ(Counted(Stone), "11 11 1"); // The timer was as far as it was.
	CHECK_FALSE(Run("Game.IsPaused()").AsBool());
	ExpectNoProblems();
	const float after = Height();
	Begin();
	Step(10);
	CHECK_EQ(Height(), after); // To the last bit, as if nobody had paused.
}

TEST_CASE_FIXTURE(Pausing, "What happened in the last step before a pause is told once")
{
	const Entity floor = Put("Floor", {});
	Scene.TryGet<Transform>(floor)->Position.y = -1.05f;
	Scene.Add(floor, Collider{.Size = {10, 1, 10}});
	Begin();
	const auto touches = [&] { return Run("self.Touches", Stone).AsInteger(); };
	for (int i = 0; i < 60 && touches() == 0; i++)
		Step();
	REQUIRE_EQ(touches(), 1);
	Tap(InputControl::Escape);
	Step(5);
	CHECK_EQ(touches(), 1);
}

TEST_CASE_FIXTURE(Pausing, "What a Pause Menu opens goes back to it, and the game waits for as long")
{
	Begin();
	Press(InputControl::Escape);
	const std::string counted = Counted(Stone);
	ClickOn("Settings...");
	CHECK_EQ(Shown(), "Hud Options");
	CHECK(IsPaused());
	ClickOn("Sound...");
	CHECK_EQ(Shown(), "Hud Sound");
	Step(5);
	CHECK(IsPaused());
	Press(InputControl::GamepadStart);
	CHECK_EQ(Shown(), "Hud Options");
	Press(InputControl::Escape);
	CHECK_EQ(Shown(), "Hud Pause");
	CHECK_EQ(Chosen(), "Settings...");
	CHECK(IsPaused());
	CHECK_EQ(Counted(Stone), counted);
	Press(InputControl::Escape);
	CHECK_EQ(Shown(), "Hud");
	CHECK_FALSE(IsPaused());
	CHECK_EQ(LayerOf(Options), 0);
	CHECK_NE(Counted(Stone), counted);
}

TEST_CASE_FIXTURE(Pausing, "A link to what the game shows leads from a Pause Menu back to the game")
{
	Link(Options, "To the game", Hud);
	for (const CanvasPurpose purpose : {CanvasPurpose::HeadsUpDisplay, CanvasPurpose::NotSet})
	{
		Scene.TryGet<Canvas>(Hud)->Purpose = purpose;
		Begin();
		Press(InputControl::Escape);
		ClickOn("Resume");
		CHECK_EQ(Shown(), "Hud");
		CHECK_FALSE(IsPaused());
		Press(InputControl::Escape);
		ClickOn("Settings...");
		ClickOn("To the game"); // Over both of them at once.
		CHECK_EQ(Shown(), "Hud");
		CHECK_FALSE(IsPaused());
		CHECK_EQ(LayerOf(Hud), 2);
		CHECK_EQ(LayerOf(Pause), 0);
	}

	// A game that a main menu has begun, and to which it leads back.
	Scene.TryGet<Canvas>(Main)->IsShown = true;
	Scene.TryGet<Canvas>(Hud)->IsShown = false;
	Link(Main, "Play", Hud);
	Link(Pause, "Leave", Main);
	Begin();
	ClickOn("Play");
	CHECK_EQ(Shown(), "Hud");
	Press(InputControl::Escape);
	CHECK_EQ(Shown(), "Hud Pause");
	ClickOn("Resume");
	CHECK_EQ(Shown(), "Hud");
	Press(InputControl::Escape);
	ClickOn("Leave");
	CHECK_EQ(Shown(), "Main");
	CHECK_FALSE(IsPaused());
}

TEST_CASE_FIXTURE(Pausing, "What a script shows is closed by its links as often as it is shown")
{
	const Entity bag = AddMenu("Bag"), over = AddMenu("Game Over");
	Scene.TryGet<Canvas>(bag)->Layer = 10;
	Scene.TryGet<Canvas>(over)->Layer = Scene.TryGet<Canvas>(Main)->Layer = 30;
	Link(bag, "Close", Hud);
	Link(over, "Main Menu", Main);
	Link(over, "Try Again", Hud);
	Link(Main, "Play", Hud);
	const auto show = [&](const char* name)
	{
		Run(std::format("World.Find('{}').Canvas.IsShown = true", name));
		Step();
	};
	for (const bool beginsWithMenu : {false, true})
	{
		Scene.TryGet<Canvas>(Main)->IsShown = beginsWithMenu;
		Scene.TryGet<Canvas>(Hud)->IsShown = !beginsWithMenu;
		Begin();
		if (beginsWithMenu)
			ClickOn("Play");
		CHECK_EQ(
			LayerOf(Hud), 2); // It came in the place of a menu, and what comes later lies on top of it all the same.
		for (int time = 0; time < 3; ++time)
		{
			show("Bag");
			CHECK_EQ(Shown(), "Hud Bag");
			ClickOn("Close");
			CHECK_EQ(Shown(), "Hud");
			show("Game Over");
			CHECK_EQ(Shown(), "Hud Game Over");
			ClickOn("Try Again");
			CHECK_EQ(Shown(), "Hud");
		}
		show("Game Over");
		ClickOn("Main Menu");
		CHECK_EQ(Shown(), beginsWithMenu ? "Main" : "Hud Main");
		ClickOn("Play");
		CHECK_EQ(Shown(), "Hud");
		CHECK_EQ(LayerOf(Hud), 2);
	}
	ExpectNoProblems();
}

TEST_CASE_FIXTURE(Pausing, "What is shown beneath a menu stays when one goes back to where that came from")
{
	const Entity bag = AddMenu("Bag");
	Scene.TryGet<Canvas>(bag)->Layer = 10;
	Link(bag, "Close", Hud);
	Link(Hud, "Open", bag, CanvasOpening::OnTop);
	Begin();
	for (int time = 0; time < 2; ++time)
	{
		Run("World.Find('Bag').Canvas.IsShown = true"); // The first time by a script, and then by the button.
		Step();
		ClickOn("Close");
		CHECK_EQ(Shown(), "Hud");
		ClickOn("Open");
		CHECK_EQ(Shown(), "Hud Bag");
		Press(InputControl::Escape); // It was opened from there, whatever closed it before.
		CHECK_EQ(Shown(), "Hud");
		CHECK_FALSE(IsPaused());
		ClickOn("Open");
		ClickOn("Close");
		CHECK_EQ(Shown(), "Hud");
	}
}

TEST_CASE_FIXTURE(Pausing, "What was closed by its link once is opened from the Pause Menu like anything else")
{
	const Entity bag = AddMenu("Bag");
	Link(bag, "Close", Hud);
	Link(Pause, "Things", bag);
	Begin();
	Run("World.Find('Bag').Canvas.IsShown = true");
	Step();
	ClickOn("Close");
	Press(InputControl::Escape);
	CHECK(IsPaused());
	ClickOn("Things");
	CHECK(IsPaused());
	CHECK_EQ(Shown(), "Hud Bag");
	Press(InputControl::Escape);
	CHECK(IsPaused());
	CHECK_EQ(Shown(), "Hud Pause");
	ClickOn("Things");
	ClickOn("Close");
	CHECK_FALSE(IsPaused());
	CHECK_EQ(Shown(), "Hud");
	ExpectNoProblems();
}

TEST_CASE_FIXTURE(Pausing, "What a Pause Menu took the place of is there again after it, as with Esc")
{
	const Entity bag = AddMenu("Bag"), talk = AddMenu("Talk");
	Link(Hud, "Things", bag);
	Link(bag, "Menu", Pause);
	Link(talk, "Wait", Pause);
	Link(Options, "To the Game", Hud);
	Scene.TryGet<Canvas>(talk)->Layer = 10;
	Begin();
	for (const bool isDeeper : {false, true})
	{
		ClickOn("Things");
		ClickOn("Menu");
		CHECK_EQ(Shown(), "Pause");
		CHECK(IsPaused());
		if (isDeeper)
			ClickOn("Settings...");
		ClickOn(isDeeper ? "To the Game" : "Resume");
		CHECK_EQ(Shown(), "Bag");
		CHECK_FALSE(IsPaused());
		Press(InputControl::Escape);
		CHECK_EQ(Shown(), "Hud");
	}
	// Nor is what a script shows gone, which may wait for an answer.
	Run("World.Find('Talk').Canvas.IsShown = true");
	Step();
	ClickOn("Wait");
	CHECK_EQ(Shown(), "Hud Pause");
	ClickOn("Resume");
	CHECK_EQ(Shown(), "Hud Talk");
	CHECK_FALSE(IsPaused());
	ExpectNoProblems();
}

TEST_CASE_FIXTURE(
	Pausing, "What a script shows stays closed when its Options lead back to the Main Menu or to the game")
{
	const Entity over = AddMenu("Game Over"), volume = AddMenu("Volume");
	Link(Main, "Play", Hud);
	Link(over, "Volume...", volume);
	Link(volume, "Main Menu", Main);
	Link(volume, "Try Again", Hud);
	Scene.TryGet<Canvas>(over)->Layer = 10;
	const auto die = [&]
	{
		Run("World.Find('Game Over').Canvas.IsShown = true");
		Step();
		ClickOn("Volume...");
	};
	Scene.TryGet<Canvas>(Main)->IsShown = true;
	Scene.TryGet<Canvas>(Hud)->IsShown = false;
	Begin();
	ClickOn("Play");
	die();
	CHECK_EQ(Shown(), "Hud Volume");
	ClickOn("Main Menu");
	CHECK_EQ(Shown(), "Main");
	ClickOn("Play");
	CHECK_EQ(Shown(), "Hud");
	Press(InputControl::Escape);
	die(); // Over the Pause Menu.
	CHECK_EQ(Shown(), "Hud Pause Volume");
	ClickOn("Try Again");
	CHECK_EQ(Shown(), "Hud");
	CHECK_FALSE(IsPaused());
	ExpectNoProblems();
}

TEST_CASE_FIXTURE(Linked, "What a script hides lies again where it lay")
{
	Scene.TryGet<Canvas>(Main)->Layer = 30;
	Begin();
	ClickOn("Options...");
	const auto layer = [&] { return Game->Content().TryGet<Canvas>(Playing(Options))->Layer; };
	CHECK_EQ(layer(), 31);
	Game->Content().TryGet<Canvas>(Playing(Options))->IsShown = false;
	Step();
	CHECK_EQ(layer(), 0);
}

TEST_CASE_FIXTURE(Pausing, "A Pause Menu that is shown by something else pauses as well")
{
	Scene.TryGet<Canvas>(Pause)->IsShown = true;
	Begin();
	Step(3);
	CHECK(IsPaused());
	CHECK_EQ(Counted(Stone), "0 0 0");
	Press(InputControl::Escape);
	CHECK_EQ(Shown(), "Hud");
	CHECK_FALSE(IsPaused());
	CHECK_FALSE(Did("Menu"));
	CHECK_EQ(Counted(Stone), "1 1 0");

	Run("World.Find('Pause').Canvas.IsShown = true");
	Step();
	CHECK(IsPaused());
	Run("World.Find('Pause').Canvas.IsShown = false");
	Step();
	CHECK_FALSE(IsPaused());
	CHECK_EQ(Counted(Stone), "2 2 0");
	ExpectNoProblems();
}

TEST_CASE_FIXTURE(Pausing, "A menu with nothing on it yet keeps the mouse as well")
{
	const Entity empty = AddCanvas("Empty", {.Size = {1000, 500}, .IsShown = false, .IsMenu = true});
	for (const Entity other : {Main, Options, Sound, Hud, Pause})
		Scene.Destroy(other);
	Begin();
	CHECK_FALSE(Game->Interface().IsMenuOpen());
	Game->Content().TryGet<Canvas>(Playing(empty))->IsShown = true;
	Step();
	CHECK(Game->Interface().IsMenuOpen());
	Game->Push({InputControl::Count, 0, {500, 250}});
	CHECK(Game->Interface().IsPointerOver());
}

TEST_CASE_FIXTURE(Pausing, "What was held before a pause is let go after it, and what was pressed in it is over")
{
	Settings.Input.Actions.push_back({.Name = "Run", .Bindings = {{InputControl::W}}});
	Settings.Input.Actions.push_back({.Name = "Jump", .Bindings = {{InputControl::E}}});
	Begin();
	const auto run = [&]() -> const ActionState& { return *Game->Input().Find("Run"); };
	Send(InputControl::W, 1);
	Step();
	CHECK(run().WasPressed);
	Press(InputControl::Escape);
	Press(InputControl::Escape); // It was held all the time.
	CHECK(run().IsDown);
	CHECK_FALSE(run().WasPressed);
	Press(InputControl::Escape);
	Send(InputControl::W, 0);
	Tap(InputControl::E);
	Step(3);
	Press(InputControl::Escape);
	CHECK(run().WasReleased);
	CHECK_FALSE(run().IsDown);
	CHECK_FALSE(Did("Jump"));
	Step();
	CHECK_FALSE(run().WasReleased);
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
