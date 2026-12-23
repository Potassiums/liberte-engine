#include "Engine/Input/InputEvent.h"

namespace Engine
{

void Describe(EnumBuilder<InputControl>& type)
{
	type.Name("InputControl");
#define ENGINE_INPUT_NAME(name) type.Value(#name, InputControl::name);
	ENGINE_INPUT_BUTTONS(ENGINE_INPUT_NAME)
	ENGINE_INPUT_AXES(ENGINE_INPUT_NAME)
	ENGINE_INPUT_MOTIONS(ENGINE_INPUT_NAME)
#undef ENGINE_INPUT_NAME
}

void AppendPointerEvents(vec2 from, vec2 to, std::vector<InputEvent>& events)
{
	events.push_back({InputControl::Count, 0, to});
	if (to.x != from.x)
		events.push_back({InputControl::MouseX, to.x - from.x});
	if (to.y != from.y)
		events.push_back({InputControl::MouseY, from.y - to.y}); // Up is positive, as on a stick.
}

} // namespace Engine
