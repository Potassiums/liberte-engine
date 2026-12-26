#include "Engine/Input/InputMap.h"
#include "Engine/Input/PlayerInput.h"
#include "Engine/Reflect/Value.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

#include <algorithm>

using namespace Engine;

namespace
{

InputMap ReadMap(std::string_view text)
{
	Result<InputMap> map = FromJson<InputMap>(*ReadJson(text), "Input");
	REQUIRE_MESSAGE(map.IsOk(), map.GetError().Describe());
	return map.Take();
}

const InputMap& SampleMap()
{
	static const InputMap s_Map = ReadMap(R"({"Actions": [
		{"Name": "Jump", "Bindings": [{"Control": "Space"}, {"Control": "GamepadSouth"}]},
		{"Name": "Move", "Kind": "Vector", "DeadZone": 0.2, "Bindings": [
			{"Control": "D"}, {"Control": "A", "Scale": -1}, {"Control": "W", "Part": "Y"}, {"Control": "S", "Part": "Y", "Scale": -1},
			{"Control": "GamepadLeftX"}, {"Control": "GamepadLeftY", "Part": "Y"}]},
		{"Name": "Look", "Kind": "Vector", "Bindings": [
			{"Control": "MouseX", "Scale": 0.1}, {"Control": "MouseY", "Scale": 0.1, "Part": "Y"}, {"Control": "GamepadRightX"}]},
		{"Name": "Throttle", "Kind": "Axis", "Bindings": [{"Control": "GamepadRightTrigger"}, {"Control": "GamepadLeftTrigger", "Scale": -1}]},
		{"Name": "Fire", "Bindings": [{"Control": "GamepadRightTrigger"}, {"Control": "WheelY"}]}
	]})");
	return s_Map;
}

struct Fixture
{
	Fixture() { Reader.SetMap(SampleMap()); }
	const ActionState& Get(std::string_view action) const { return *Reader.Find(action); }
	// "down", "pressed", "released" as they apply.
	std::string Button(std::string_view action) const
	{
		const ActionState& state = Get(action);
		return std::string(state.IsDown ? "down " : "") + (state.WasPressed ? "pressed " : "") +
			   (state.WasReleased ? "released " : "");
	}
	void Push(InputControl control, float value) { Reader.Push({control, value}); }

	InputReader Reader;
};

} // namespace

TEST_SUITE_BEGIN("Input");

TEST_CASE("Every control has the name it is bound by")
{
	const Type& type = TypeOf<InputControl>();
	const Result<void> good = CheckType(type);
	CHECK_MESSAGE(good.IsOk(), good.GetError().Message);
	CHECK_EQ(type.Values.size(), s_InputControlCount);
	for (const char* key : {"A", "W", "X", "Y", "Z", "Space", "GamepadLeftX", "WheelY"})
	{
		const Result<InputControl> control = FromJson<InputControl>(key, "Control");
		REQUIRE_MESSAGE(control.IsOk(), control.GetError().Message);
		CHECK_EQ(ToJson(*control), Json(key));
	}
	CHECK_EQ(static_cast<int>(InputControl::X) - static_cast<int>(InputControl::A), 'X' - 'A');
}

TEST_CASE_FIXTURE(Fixture, "A key that is held is pressed once")
{
	Reader.Step();
	CHECK_EQ(Button("Jump"), "");
	Push(InputControl::Space, 1);
	CHECK_EQ(Button("Jump"), ""); // Nothing changes in the middle of a step.
	Reader.Step();
	CHECK_EQ(Button("Jump"), "down pressed ");
	CHECK_EQ(Get("Jump").Value.x, 1);
	CHECK_EQ(Reader.ValueOf(InputControl::Space), 1);
	Reader.Step();
	CHECK_EQ(Button("Jump"), "down ");
	Push(InputControl::Space, 0);
	Reader.Step();
	CHECK_EQ(Button("Jump"), "released ");
	Reader.Step();
	CHECK_EQ(Button("Jump"), "");
}

TEST_CASE_FIXTURE(Fixture, "A tap shorter than a step is not lost")
{
	Push(InputControl::Space, 1);
	Push(InputControl::Space, 0);
	Reader.Step();
	CHECK_EQ(Button("Jump"), "pressed released ");
	Reader.Step();
	CHECK_EQ(Button("Jump"), "");
	Push(InputControl::Space, 1);
	Reader.Step();
	Push(InputControl::Space, 0);
	Push(InputControl::Space, 1);
	Reader.Step();
	CHECK_EQ(Button("Jump"), "down pressed released ");
}

TEST_CASE_FIXTURE(Fixture, "Two keys for one action are one press")
{
	Push(InputControl::Space, 1);
	Reader.Step();
	Push(InputControl::GamepadSouth, 1);
	Reader.Step();
	CHECK_EQ(Button("Jump"), "down ");
	Push(InputControl::Space, 0);
	Reader.Step();
	CHECK_EQ(Button("Jump"), "down ");
	Push(InputControl::GamepadSouth, 0);
	Reader.Step();
	CHECK_EQ(Button("Jump"), "released ");
}

TEST_CASE_FIXTURE(Fixture, "Keys and sticks make a direction no longer than 1")
{
	Push(InputControl::D, 1);
	Reader.Step();
	CHECK_EQ(Get("Move").Value, vec2(1, 0));
	Push(InputControl::W, 1);
	Reader.Step();
	CHECK_EQ(glm::length(Get("Move").Value), doctest::Approx(1));
	CHECK_EQ(Get("Move").Value.y, doctest::Approx(0.7071));
	Push(InputControl::A, 1); // Against D.
	Reader.Step();
	CHECK_EQ(Get("Move").Value, vec2(0, 1));
	for (const InputControl control : {InputControl::A, InputControl::D, InputControl::W})
		Push(control, 0);

	Push(InputControl::GamepadLeftX, 0.1f);
	Push(InputControl::GamepadLeftY, 0.1f);
	Reader.Step();
	CHECK_EQ(Get("Move").Value, vec2(0)); // Within the dead zone of 0.2.
	Push(InputControl::GamepadLeftX, 0);
	Push(InputControl::GamepadLeftY, 0.6f);
	Reader.Step();
	CHECK_EQ(Get("Move").Value.y, doctest::Approx(0.5)); // Halfway between 0.2 and 1.
	Push(InputControl::GamepadLeftX, 0.9f);
	Push(InputControl::GamepadLeftY, 0.9f);
	Reader.Step();
	CHECK_EQ(glm::length(Get("Move").Value), doctest::Approx(1));
}

TEST_CASE_FIXTURE(Fixture, "What the mouse moved adds up and counts once")
{
	Push(InputControl::MouseX, 30);
	Push(InputControl::MouseX, 20);
	Push(InputControl::MouseY, -10);
	Reader.Step();
	CHECK_EQ(Get("Look").Value.x, doctest::Approx(5)); // Not held to 1.
	CHECK_EQ(Get("Look").Value.y, doctest::Approx(-1));
	CHECK_EQ(Reader.ValueOf(InputControl::MouseX), 50);
	Reader.Step();
	CHECK_EQ(Get("Look").Value, vec2(0));
	Reader.Push({InputControl::Count, 0, {12, 34}});
	CHECK_EQ(Reader.Pointer(), vec2(12, 34));
}

TEST_CASE_FIXTURE(Fixture, "Triggers and the wheel can be axes and buttons")
{
	Push(InputControl::GamepadRightTrigger, 0.4f);
	Reader.Step();
	CHECK_GT(Get("Throttle").Value.x, 0.25f);
	CHECK_EQ(Button("Fire"), "");
	Push(InputControl::GamepadRightTrigger, 1);
	Reader.Step();
	CHECK_EQ(Get("Throttle").Value.x, 1);
	CHECK_EQ(Button("Fire"), "down pressed ");
	Push(InputControl::GamepadRightTrigger, 0);
	Push(InputControl::GamepadLeftTrigger, 1);
	Reader.Step();
	CHECK_EQ(Get("Throttle").Value.x, -1);
	CHECK_EQ(Button("Fire"), "released ");
	Push(InputControl::WheelY, 1);
	Reader.Step();
	CHECK_EQ(Button("Fire"), "down pressed ");
	Reader.Step();
	CHECK_EQ(Button("Fire"), "released ");
}

TEST_CASE("Each reader sees a press once, however often it steps")
{
	// Sixty steps a second for the game, more or fewer pictures: every press reaches both, and no more than once.
	for (const int stepsPerFrame : {0, 1, 3})
	{
		InputReader steps, frames;
		steps.SetMap(SampleMap());
		frames.SetMap(SampleMap());
		int seenBySteps = 0, seenByFrames = 0;
		for (int frame = 0; frame < 12; frame++)
		{
			if (frame % 4 != 3)
				for (InputReader* reader : {&steps, &frames})
					reader->Push({InputControl::Space, frame % 4 == 0 ? 1.0f : 0.0f});
			for (int step = 0; step < (stepsPerFrame ? stepsPerFrame : frame % 2); step++)
			{
				steps.Step();
				seenBySteps += steps.Find("Jump")->WasPressed;
			}
			frames.Step();
			seenByFrames += frames.Find("Jump")->WasPressed;
		}
		CHECK_EQ(seenBySteps, 3);
		CHECK_EQ(seenByFrames, 3);
	}
}

TEST_CASE_FIXTURE(Fixture, "Another map takes over what is held")
{
	Push(InputControl::Space, 1);
	Reader.Step();
	Reader.SetMap(ReadMap(R"({"Actions": [{"Name": "Accept", "Bindings": [{"Control": "Space"}]}]})"));
	CHECK_EQ(Reader.Find("Jump"), nullptr);
	CHECK_EQ(Button("Accept"), "down "); // Not pressed: that was for something else.
}

TEST_CASE("An input map is checked and survives being saved")
{
	const Json json = ToJson(SampleMap());
	CHECK_EQ(ToJson(ReadMap(WriteJson(json))), json);
	const auto failure = [](std::string_view text)
	{ return FromJson<InputMap>(*ReadJson(text), "Input").GetError().Message; };
	CHECK(failure(R"({"Actions": [{"Name": "Jump", "Bindings": [{"Control": "Spcae"}]}]})")
			.ends_with("not the text \"Spcae\". Did you mean 'Space'?"));
	CHECK_EQ(
		failure(R"({"Actions": [{"Name": "Jump"}, {"Name": "Jump"}]})"), "Input: there are two actions called 'Jump'");
	CHECK(failure(R"({"Actions": [{"Name": "Jump", "Bindings": [{}]}]})")
			.starts_with("Input.Actions[0].Bindings[0].Control is missing"));
	CHECK_EQ(TypeOf<InputControl>().Values.size(), s_InputControlCount);
}

namespace
{
struct Players
{
	InputMap Defaults = ReadMap(R"({"Players":2,"Actions":[
		{"Name":"Hit","Bindings":[{"Id":"Pad","Control":"GamepadWest"},
			{"Control":"U","Player":1},{"Control":"Keypad4","Player":2}],
			"Rules":{"BlockedCategories":["GamepadDPad"],"BlockedControls":["GamepadStart"]}},
		{"Name":"Jump","Bindings":[{"Id":"Pad","Control":"GamepadNorth"}]},
		{"Name":"Left","Bindings":[{"Control":"GamepadLeftX","Direction":"Negative"}]}
	]})");
	PlayerInput Inputs{Defaults};
	RebindOptions Hit{.Action = "Hit", .Binding = "Pad"};
	Players()
	{
		Inputs.Connect({3, "Pad", "identical"});
		Inputs.Connect({4, "Pad", "identical"});
	}
	bool Send(InputControl control, float value = 1, int device = 3)
	{
		InputEvent event{control, value, {}, device};
		if (Inputs.Capture(event))
			return true;
		Inputs.Deliver(event);
		return false;
	}
	const ActionState& HitOf(int player) { return *Inputs.ForPlayer(player)->Find("Hit"); }
	void Step() { Inputs.Step(1.0 / 60, false); }
};
} // namespace

TEST_CASE_FIXTURE(Players, "Two identical gamepads, a split keyboard and independent releases")
{
	CHECK_FALSE(Inputs.ForPlayer(3));
	Send(InputControl::GamepadWest);
	Send(InputControl::GamepadWest, 1, 4);
	Step();
	CHECK(HitOf(1).WasPressed);
	CHECK(HitOf(2).WasPressed);
	Inputs.Disconnect(3);
	Step();
	CHECK(HitOf(1).WasReleased);
	CHECK(HitOf(2).IsDown);
	Send(InputControl::GamepadWest, 0, 4);
	Send(InputControl::U, 1, KeyboardId);
	Step();
	CHECK(HitOf(1).IsDown);
	CHECK_FALSE(HitOf(2).IsDown);
	Send(InputControl::U, 0, KeyboardId);
	Send(InputControl::Keypad4, 1, KeyboardId);
	Step();
	CHECK_FALSE(HitOf(1).IsDown);
	CHECK(HitOf(2).IsDown);
}

TEST_CASE_FIXTURE(Players, "Assigning held pads neither sticks nor presses on the new player")
{
	Send(InputControl::GamepadWest);
	Step();
	REQUIRE(Inputs.Assign(3, 2));
	Step();
	CHECK(HitOf(1).WasReleased);
	CHECK_FALSE(HitOf(2).IsDown);
	Send(InputControl::GamepadWest, 0);
	Send(InputControl::GamepadWest);
	Send(InputControl::GamepadWest, 1, 4);
	Send(InputControl::GamepadWest, 0);
	Step();
	CHECK(HitOf(2).IsDown);
	Inputs.Disconnect(4);
	Step();
	CHECK(HitOf(2).WasReleased);
}

TEST_CASE_FIXTURE(Players, "Rebinding waits indefinitely through bad choices, ignoring other players and drift")
{
	using enum InputControl;
	REQUIRE(Inputs.Begin(Hit));
	Inputs.Step(600, false);
	CHECK(Inputs.State().Status == "Listening");
	CHECK_FALSE(Send(GamepadWest, 1, 4));
	CHECK(Send(GamepadLeftX, 0.1f));
	CHECK(Inputs.State().Status == "Listening");
	CHECK(Send(GamepadLeft));
	CHECK(Inputs.State().Error == "BlockedCategory");
	CHECK(Send(GamepadLeft, 0));
	CHECK(Send(GamepadStart));
	CHECK(Inputs.State().Error == "BlockedControl");
	CHECK(Inputs.Bindings(1, "Hit")[0].Control == GamepadWest);
	CHECK(Send(GamepadRightTrigger, 0.9f));
	CHECK(Inputs.State().Status == "Completed");
	CHECK(Send(GamepadRightTrigger, 0.7f));
	Step();
	CHECK_FALSE(HitOf(1).IsDown);
	CHECK(HitOf(2).IsDown);
	CHECK(Send(GamepadRightTrigger, 0));
	Send(GamepadRightTrigger, 1);
	Step();
	CHECK(HitOf(1).WasPressed);
	CHECK(Inputs.Bindings(2, "Hit")[0].Control == GamepadWest);
}

TEST_CASE_FIXTURE(Players, "Binding conflicts are resolved atomically and profiles can be restored")
{
	REQUIRE(Inputs.Select(1, "Stick"));
	REQUIRE(Inputs.Begin(Hit));
	CHECK(Send(InputControl::GamepadNorth));
	CHECK(Inputs.State().Status == "Conflict");
	CHECK(Inputs.State().OtherAction == "Jump");
	CHECK(Inputs.Bindings(1, "Hit")[0].Control == InputControl::GamepadWest);
	REQUIRE(Inputs.Resolve(BindingConflict::Swap));
	CHECK(Inputs.Bindings(1, "Jump")[0].Control == InputControl::GamepadWest);
	REQUIRE(Inputs.Select(1, "Default"));
	CHECK(Inputs.Bindings(1, "Jump")[0].Control == InputControl::GamepadNorth);
	REQUIRE(Inputs.Select(1, "Stick"));
	CHECK(Inputs.Bindings(1, "Hit")[0].Control == InputControl::GamepadNorth);
	REQUIRE(Inputs.Clear(Hit));
	CHECK(Inputs.Bindings(1, "Hit")[0].Disabled);
	REQUIRE(Inputs.Reset(1));
	CHECK_FALSE(Inputs.Bindings(1, "Hit")[0].Disabled);
}

TEST_CASE_FIXTURE(Players, "Cancel, optional timeout and disconnect preserve the old control")
{
	REQUIRE(Inputs.Begin(Hit));
	CHECK(Send(InputControl::Escape, 1, KeyboardId));
	CHECK(Inputs.State().Status == "Cancelled");
	Hit.Timeout = 1;
	REQUIRE(Inputs.Begin(Hit));
	Inputs.Step(1, true);
	CHECK(Inputs.State().Status == "TimedOut");
	REQUIRE(Inputs.Begin(Hit));
	Inputs.Disconnect(3);
	CHECK(Inputs.State().Status == "DeviceDisconnected");
	CHECK(Inputs.Bindings(1, "Hit")[0].Control == InputControl::GamepadWest);
}

TEST_CASE_FIXTURE(Players, "A held button and a tilted stick must return to rest before capture")
{
	Send(InputControl::GamepadSouth);
	Send(InputControl::GamepadRightX, 0.8f);
	REQUIRE(Inputs.Begin(Hit));
	Send(InputControl::GamepadSouth);
	Send(InputControl::GamepadRightX, 0.55f);
	Send(InputControl::GamepadRightX, 0.9f);
	CHECK(Inputs.State().Status == "Listening");
	Send(InputControl::GamepadRightX, 0.1f);
	CHECK(Send(InputControl::GamepadRightX, -0.9f));
	CHECK(Inputs.Bindings(1, "Hit")[0].Direction == AxisDirection::Negative);
	CHECK(Send(InputControl::GamepadRightX, 0));
	Step();
	Send(InputControl::GamepadRightX, 1);
	Step();
	CHECK_FALSE(HitOf(1).IsDown);
	Send(InputControl::GamepadRightX, -1);
	Step();
	CHECK(HitOf(1).WasPressed);
}

TEST_CASE_FIXTURE(Players, "A swap validates both sides and replacement respects required slots")
{
	Defaults.Actions[1].Rules.BlockedControls = {InputControl::GamepadWest};
	Defaults.Actions[1].Rules.CanClear = false;
	PlayerInput input(Defaults);
	REQUIRE(input.Bind(Hit, InputControl::GamepadNorth));
	CHECK_FALSE(input.Resolve(BindingConflict::Swap));
	CHECK_FALSE(input.Resolve(BindingConflict::Replace));
	input.Cancel();
	CHECK(input.Bindings(1, "Hit")[0].Control == InputControl::GamepadWest);
	CHECK(input.Bindings(1, "Jump")[0].Control == InputControl::GamepadNorth);
	CHECK_FALSE(input.Bind(Hit, InputControl::GamepadUp));
	CHECK_FALSE(input.Bind(Hit, InputControl::Space));
	CHECK_FALSE(input.Clear({.Action = "Jump", .Binding = "Pad"}));
}

TEST_CASE_FIXTURE(Players, "A tap following a successful capture in the same step is still a tap")
{
	REQUIRE(Inputs.Begin(Hit));
	CHECK(Send(InputControl::GamepadSouth));
	CHECK(Send(InputControl::GamepadSouth, 0));
	CHECK_FALSE(Send(InputControl::GamepadSouth));
	CHECK_FALSE(Send(InputControl::GamepadSouth, 0));
	Step();
	CHECK(HitOf(1).WasPressed);
	CHECK(HitOf(1).WasReleased);
	CHECK_FALSE(HitOf(1).IsDown);
}

TEST_CASE_FIXTURE(Players, "A saved swap stays atomic when the project locks one side")
{
	Tests::TemporaryFolder folder;
	const auto path = folder / "Pads.json";
	PlayerInput first(Defaults, path);
	REQUIRE(first.Bind(Hit, InputControl::GamepadNorth));
	REQUIRE(first.Resolve(BindingConflict::Swap));
	REQUIRE(first.Save());
	Defaults.Actions[1].Rules.CanRebind = false;
	PlayerInput second(Defaults, path);
	CHECK(second.Bindings(1, "Hit")[0].Control == InputControl::GamepadWest);
	CHECK(second.Bindings(1, "Jump")[0].Control == InputControl::GamepadNorth);
}

TEST_CASE_FIXTURE(Players, "Directional stick presses distinguish both sides and join consumes Start")
{
	Send(InputControl::GamepadLeftX, 1);
	Step();
	CHECK_FALSE(Inputs.Find("Left")->IsDown);
	Send(InputControl::GamepadLeftX, -1);
	Step();
	CHECK(Inputs.Find("Left")->WasPressed);
	Defaults.Assignment = AssignmentMode::Join;
	PlayerInput join(Defaults);
	InputEvent event{InputControl::GamepadStart, 1, {}, 5};
	CHECK(join.Capture(event));
	CHECK(join.Devices().back().Player == 1);
	event.Value = 0;
	CHECK(join.Capture(event));
}

TEST_CASE_FIXTURE(Players, "Saved slots survive reordering and respect new restrictions")
{
	Tests::TemporaryFolder folder;
	const auto path = folder / "Pads.json";
	PlayerInput first(Defaults, path);
	REQUIRE(first.Select(1, "Stick"));
	REQUIRE(first.SetDeadZone(1, "Left", 0.4f));
	REQUIRE(first.Bind(Hit, InputControl::GamepadRightBumper));
	REQUIRE(first.Save());
	std::ranges::reverse(Defaults.Actions);
	PlayerInput second(Defaults, path);
	CHECK(second.Profile(1) == "Stick");
	CHECK_EQ(second.Map().Actions[0].DeadZone, 0.4f);
	CHECK(second.Bindings(1, "Hit")[0].Control == InputControl::GamepadRightBumper);
	CHECK(second.Bindings(2, "Hit")[0].Control == InputControl::GamepadWest);
	Defaults.Actions.back().Rules.BlockedControls.push_back(InputControl::GamepadRightBumper);
	PlayerInput updated(Defaults, path);
	CHECK(updated.Bindings(1, "Hit")[0].Control == InputControl::GamepadWest);
}

TEST_SUITE_END();
