#include "Engine/Platform/Gamepad.h"

#include <GLFW/glfw3.h>

namespace Engine
{

// In GLFW's order of buttons and axes.
static constexpr std::array s_GamepadButtons = {InputControl::GamepadSouth, InputControl::GamepadEast,
	InputControl::GamepadWest, InputControl::GamepadNorth, InputControl::GamepadLeftBumper,
	InputControl::GamepadRightBumper, InputControl::GamepadBack, InputControl::GamepadStart, InputControl::GamepadGuide,
	InputControl::GamepadLeftStick, InputControl::GamepadRightStick, InputControl::GamepadUp,
	InputControl::GamepadRight, InputControl::GamepadDown, InputControl::GamepadLeft};
static_assert(s_GamepadButtons.size() == GLFW_GAMEPAD_BUTTON_LAST + 1);
static constexpr std::array s_GamepadAxes = {InputControl::GamepadLeftX, InputControl::GamepadLeftY,
	InputControl::GamepadRightX, InputControl::GamepadRightY, InputControl::GamepadLeftTrigger,
	InputControl::GamepadRightTrigger};
static_assert(s_GamepadAxes.size() == GLFW_GAMEPAD_AXIS_LAST + 1);

void AppendGamepadEvents(
	const GLFWgamepadstate* state, ControlValues& last, std::vector<InputEvent>& events, int device)
{
	const auto tell = [&](InputControl control, float value)
	{
		float& before = last[static_cast<size_t>(control)];
		if (before != value)
			events.push_back({control, value, {}, device});
		before = value;
	};
	for (size_t i = 0; i < s_GamepadButtons.size(); i++)
		tell(s_GamepadButtons[i], state && state->buttons[i] == GLFW_PRESS ? 1.0f : 0.0f);
	for (size_t i = 0; i < s_GamepadAxes.size(); i++)
	{
		// A trigger at rest is at -1, so without a gamepad 0 must not go through the conversion below.
		float value = 0;
		if (state && (i == GLFW_GAMEPAD_AXIS_LEFT_TRIGGER || i == GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER))
			value = (state->axes[i] + 1) / 2;
		else if (state && (i == GLFW_GAMEPAD_AXIS_LEFT_Y || i == GLFW_GAMEPAD_AXIS_RIGHT_Y))
			value = -state->axes[i]; // GLFW's sticks count downwards.
		else if (state)
			value = state->axes[i];
		tell(s_GamepadAxes[i], value);
	}
}

} // namespace Engine
