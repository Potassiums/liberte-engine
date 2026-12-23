#pragma once
// What a person can press, tilt or move, and the events that say so. They come from a window or are made up by a test
// or the automation interface: nobody further on can tell the difference.
#include "Engine/Reflect/Type.h"

#include <cstdint>

namespace Engine
{

// Keys are named by their place on a US keyboard, whatever is printed on them, so that WASD is a cross everywhere.
// The names are the ones in input maps.
// clang-format off
#define ENGINE_INPUT_BUTTONS(X) \
	X(A) X(B) X(C) X(D) X(E) X(F) X(G) X(H) X(I) X(J) X(K) X(L) X(M) \
	X(N) X(O) X(P) X(Q) X(R) X(S) X(T) X(U) X(V) X(W) X(X) X(Y) X(Z) \
	X(Digit0) X(Digit1) X(Digit2) X(Digit3) X(Digit4) X(Digit5) X(Digit6) X(Digit7) X(Digit8) X(Digit9) \
	X(F1) X(F2) X(F3) X(F4) X(F5) X(F6) X(F7) X(F8) X(F9) X(F10) X(F11) X(F12) \
	X(Escape) X(Enter) X(Tab) X(Space) X(Backspace) X(Insert) X(Delete) X(Home) X(End) X(PageUp) X(PageDown) \
	X(Left) X(Right) X(Up) X(Down) \
	X(CapsLock) X(ScrollLock) X(NumLock) X(PrintScreen) X(Pause) X(Menu) \
	X(LeftShift) X(LeftControl) X(LeftAlt) X(LeftSuper) X(RightShift) X(RightControl) X(RightAlt) X(RightSuper) \
	X(Apostrophe) X(Comma) X(Minus) X(Period) X(Slash) X(Semicolon) X(Equal) \
	X(LeftBracket) X(Backslash) X(RightBracket) X(Backquote) X(IntlBackslash) \
	X(Keypad0) X(Keypad1) X(Keypad2) X(Keypad3) X(Keypad4) X(Keypad5) X(Keypad6) X(Keypad7) X(Keypad8) X(Keypad9) \
	X(KeypadDecimal) X(KeypadDivide) X(KeypadMultiply) X(KeypadSubtract) X(KeypadAdd) X(KeypadEnter) X(KeypadEqual) \
	X(MouseLeft) X(MouseRight) X(MouseMiddle) X(MouseBack) X(MouseForward) \
	X(GamepadSouth) X(GamepadEast) X(GamepadWest) X(GamepadNorth) X(GamepadLeftBumper) X(GamepadRightBumper) \
	X(GamepadBack) X(GamepadStart) X(GamepadGuide) X(GamepadLeftStick) X(GamepadRightStick) \
	X(GamepadUp) X(GamepadRight) X(GamepadDown) X(GamepadLeft)
// From -1 to 1, right and up being positive; triggers from 0 to 1.
#define ENGINE_INPUT_AXES(X) \
	X(GamepadLeftX) X(GamepadLeftY) X(GamepadRightX) X(GamepadRightY) X(GamepadLeftTrigger) X(GamepadRightTrigger)
// How far something moved, not where it is: pixels to the right and upwards, notches of the wheel away from the user.
#define ENGINE_INPUT_MOTIONS(X) X(MouseX) X(MouseY) X(WheelX) X(WheelY)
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
};

} // namespace Engine
