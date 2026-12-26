#pragma once
// What a person can press, tilt or move, and the events that say so. They come from a window or are made up by a test
// or the automation interface: nobody further on can tell the difference.
#include "Engine/Reflect/Type.h"

#include <cstdint>
#include <vector>

namespace Engine
{

// Keys are named by their place on a US keyboard, whatever is printed on them, so that WASD is a cross everywhere.
// The names are the ones in input maps. The lists' parameter is a small x, because X is a key.
// clang-format off
#define ENGINE_INPUT_BUTTONS(x) \
	x(A) x(B) x(C) x(D) x(E) x(F) x(G) x(H) x(I) x(J) x(K) x(L) x(M) \
	x(N) x(O) x(P) x(Q) x(R) x(S) x(T) x(U) x(V) x(W) x(X) x(Y) x(Z) \
	x(Digit0) x(Digit1) x(Digit2) x(Digit3) x(Digit4) x(Digit5) x(Digit6) x(Digit7) x(Digit8) x(Digit9) \
	x(F1) x(F2) x(F3) x(F4) x(F5) x(F6) x(F7) x(F8) x(F9) x(F10) x(F11) x(F12) \
	x(Escape) x(Enter) x(Tab) x(Space) x(Backspace) x(Insert) x(Delete) x(Home) x(End) x(PageUp) x(PageDown) \
	x(Left) x(Right) x(Up) x(Down) \
	x(CapsLock) x(ScrollLock) x(NumLock) x(PrintScreen) x(Pause) x(Menu) \
	x(LeftShift) x(LeftControl) x(LeftAlt) x(LeftSuper) x(RightShift) x(RightControl) x(RightAlt) x(RightSuper) \
	x(Apostrophe) x(Comma) x(Minus) x(Period) x(Slash) x(Semicolon) x(Equal) \
	x(LeftBracket) x(Backslash) x(RightBracket) x(Backquote) x(IntlBackslash) \
	x(Keypad0) x(Keypad1) x(Keypad2) x(Keypad3) x(Keypad4) x(Keypad5) x(Keypad6) x(Keypad7) x(Keypad8) x(Keypad9) \
	x(KeypadDecimal) x(KeypadDivide) x(KeypadMultiply) x(KeypadSubtract) x(KeypadAdd) x(KeypadEnter) x(KeypadEqual) \
	x(MouseLeft) x(MouseRight) x(MouseMiddle) x(MouseBack) x(MouseForward) \
	x(GamepadSouth) x(GamepadEast) x(GamepadWest) x(GamepadNorth) x(GamepadLeftBumper) x(GamepadRightBumper) \
	x(GamepadBack) x(GamepadStart) x(GamepadGuide) x(GamepadLeftStick) x(GamepadRightStick) \
	x(GamepadUp) x(GamepadRight) x(GamepadDown) x(GamepadLeft)
// From -1 to 1, right and up being positive; triggers from 0 to 1.
#define ENGINE_INPUT_AXES(x) \
	x(GamepadLeftX) x(GamepadLeftY) x(GamepadRightX) x(GamepadRightY) x(GamepadLeftTrigger) x(GamepadRightTrigger)
// How far something moved, not where it is: pixels to the right and upwards, notches of the wheel away from the user.
#define ENGINE_INPUT_MOTIONS(x) x(MouseX) x(MouseY) x(WheelX) x(WheelY)
// clang-format on

enum class InputControl : uint8_t
{
// clang-format off
#define ENGINE_INPUT_NAME(name) name,
	ENGINE_INPUT_BUTTONS(ENGINE_INPUT_NAME)
	ENGINE_INPUT_AXES(ENGINE_INPUT_NAME)
	ENGINE_INPUT_MOTIONS(ENGINE_INPUT_NAME)
#undef ENGINE_INPUT_NAME
	Count
	// clang-format on
};
void Describe(EnumBuilder<InputControl>& type);

inline constexpr size_t s_InputControlCount = static_cast<size_t>(InputControl::Count);
inline bool IsButton(InputControl control)
{
	return control < InputControl::GamepadLeftX;
}
inline bool IsMotion(InputControl control)
{
	return control >= InputControl::MouseX && control < InputControl::Count;
}

struct InputEvent
{
	InputControl Control = InputControl::Count; // Count: only the pointer moved.
	// Buttons: 1 pressed, 0 let go. Axes: where they are now. Motions: how far since the last event.
	float Value = 0;
	// Where the mouse pointer is, in pixels from the upper left corner of the picture.
	vec2 Pointer{0.0f};
	// 0 on old recordings: the keyboard, mouse or first pad, according to Control.
	int Device = 0;
};

inline constexpr int KeyboardId = 1, MouseId = 2, FirstGamepadId = 3;
inline int DefaultDevice(InputControl control)
{
	if (control < InputControl::MouseLeft)
		return KeyboardId;
	return control >= InputControl::GamepadSouth && control < InputControl::MouseX ? FirstGamepadId : MouseId;
}

struct GamepadInfo
{
	int Id = 0;
	std::string Name, Guid;
};

// What a mouse says when its pointer goes from one place to another, both in pixels.
void AppendPointerEvents(vec2 from, vec2 to, std::vector<InputEvent>& events);

} // namespace Engine
