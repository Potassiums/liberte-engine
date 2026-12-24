#include "Engine/Platform/Gamepad.h"
#include "Engine/Platform/Window.h"

#include <doctest/doctest.h>

#define GLFW_INCLUDE_NONE
#ifdef _WIN32
#define GLFW_EXPOSE_NATIVE_WIN32
#endif
#include <GLFW/glfw3.h>
#ifdef _WIN32
#include <GLFW/glfw3native.h>
#endif

using namespace Engine;

TEST_SUITE_BEGIN("Window");

TEST_CASE("A gamepad's changes become events, and none are made up without one")
{
	ControlValues last{};
	std::vector<InputEvent> events;
	AppendGamepadEvents(nullptr, last, events);
	CHECK(events.empty());

	GLFWgamepadstate state{};
	state.axes[GLFW_GAMEPAD_AXIS_LEFT_TRIGGER] = state.axes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER] = -1; // At rest.
	AppendGamepadEvents(&state, last, events);
	CHECK(events.empty());

	state.buttons[GLFW_GAMEPAD_BUTTON_A] = GLFW_PRESS;
	state.axes[GLFW_GAMEPAD_AXIS_LEFT_Y] = -1; // GLFW: all the way up.
	state.axes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER] = 0;
	AppendGamepadEvents(&state, last, events);
	REQUIRE_EQ(events.size(), 3);
	CHECK_EQ(events[0].Control, InputControl::GamepadSouth);
	CHECK_EQ(events[0].Value, 1);
	CHECK_EQ(events[1].Control, InputControl::GamepadLeftY);
	CHECK_EQ(events[1].Value, 1);
	CHECK_EQ(events[2].Control, InputControl::GamepadRightTrigger);
	CHECK_EQ(events[2].Value, 0.5f);
	events.clear();
	AppendGamepadEvents(&state, last, events);
	CHECK(events.empty());

	AppendGamepadEvents(nullptr, last, events); // Unplugged while held.
	REQUIRE_EQ(events.size(), 3);
	for (const InputEvent& event : events)
		CHECK_EQ(event.Value, 0);
}

#ifdef _WIN32
// The window is never shown; the messages are put into its own queue, where the system would put them.

TEST_CASE("Keys and mouse of a window become events")
{
	Result<std::unique_ptr<Window>> window =
		Window::Create({.Title = "Test", .Width = 640, .Height = 360, .Visible = false});
	REQUIRE_MESSAGE(window.IsOk(), window.GetError().Describe());
	Window::PollEvents();
	(*window)->TakeEvents();

	const HWND native = glfwGetWin32Window((*window)->Native());
	const auto key = [&](UINT message, WPARAM code)
	{
		const LPARAM place = MapVirtualKeyW(static_cast<UINT>(code), MAPVK_VK_TO_VSC) << 16;
		PostMessageW(native, message, code, message == WM_KEYUP ? place | 0xC0000001 : place | 1);
	};
	key(WM_KEYDOWN, 'W');
	key(WM_KEYDOWN, 'W'); // The system repeats a key that is held.
	key(WM_KEYDOWN, VK_F5);
	key(WM_KEYUP, 'W');
	key(WM_KEYUP, VK_F5);
	PostMessageW(native, WM_MOUSEMOVE, 0, MAKELPARAM(100, 50));
	PostMessageW(native, WM_MOUSEMOVE, 0, MAKELPARAM(110, 45));
	PostMessageW(native, WM_RBUTTONDOWN, MK_RBUTTON, MAKELPARAM(110, 45));
	PostMessageW(native, WM_RBUTTONUP, 0, MAKELPARAM(110, 45));
	PostMessageW(native, WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), 0);
	Window::PollEvents();
	const std::vector<InputEvent> events = (*window)->TakeEvents();

	std::vector<std::pair<InputControl, float>> buttons;
	vec2 moved(0.0f), pointer(0.0f);
	float wheel = 0;
	for (const InputEvent& event : events)
	{
		if (event.Control == InputControl::Count)
			pointer = event.Pointer;
		else if (event.Control == InputControl::MouseX)
			moved.x = event.Value; // Of the last movement.
		else if (event.Control == InputControl::MouseY)
			moved.y = event.Value;
		else if (event.Control == InputControl::WheelY)
			wheel += event.Value;
		else
			buttons.emplace_back(event.Control, event.Value);
	}
	using Buttons = std::vector<std::pair<InputControl, float>>;
	CHECK(buttons == Buttons{{InputControl::W, 1.0f}, {InputControl::F5, 1.0f}, {InputControl::W, 0.0f},
						 {InputControl::F5, 0.0f}, {InputControl::MouseRight, 1.0f}, {InputControl::MouseRight, 0.0f}});
	CHECK_EQ(pointer, vec2(110, 45));
	CHECK_EQ(moved, vec2(10, 5)); // Up is positive.
	CHECK_EQ(wheel, 1);
	CHECK((*window)->TakeEvents().empty());

	// Motions that wait can be dropped, and only they: the next is counted from where the last one ended.
	PostMessageW(native, WM_MOUSEMOVE, 0, MAKELPARAM(500, 300));
	key(WM_KEYDOWN, 'D');
	key(WM_KEYUP, 'D');
	(*window)->DropMotion();
	PostMessageW(native, WM_MOUSEMOVE, 0, MAKELPARAM(503, 300));
	Window::PollEvents();
	std::vector<InputEvent> left = (*window)->TakeEvents();
	std::erase_if(left, [](const InputEvent& event) { return event.Control == InputControl::Count; });
	REQUIRE_EQ(left.size(), 3);
	CHECK_EQ(left[0].Control, InputControl::D);
	CHECK_EQ(left[1].Control, InputControl::D);
	CHECK_EQ(left[2].Control, InputControl::MouseX);
	CHECK_EQ(left[2].Value, 3);

	// What is still held when the focus goes is let go.
	key(WM_KEYDOWN, 'A');
	Window::PollEvents();
	SendMessageW(native, WM_KILLFOCUS, 0, 0);
	const std::vector<InputEvent> after = (*window)->TakeEvents();
	REQUIRE_EQ(after.size(), 2);
	CHECK_EQ(after[1].Control, InputControl::A);
	CHECK_EQ(after[1].Value, 0);
}

#endif

TEST_SUITE_END();
