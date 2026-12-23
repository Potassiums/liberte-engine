#include "Engine/Input/InputMap.h"
#include "Engine/Reflect/Value.h"

#include <doctest/doctest.h>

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

TEST_SUITE_END();
