#pragma once
// A gamepad's state, as GLFW gives it, turned into events. Apart from the window so that it can be tested without one.
#include "Engine/Input/InputEvent.h"

#include <array>
#include <vector>

struct GLFWgamepadstate;

namespace Engine
{

using ControlValues = std::array<float, s_InputControlCount>;

// Adds an event for whatever differs from `last`, and changes `last`. Null, no gamepad: everything is let go.
void AppendGamepadEvents(
	const GLFWgamepadstate* state, ControlValues& last, std::vector<InputEvent>& events, int device = FirstGamepadId);

} // namespace Engine
