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

} // namespace Engine
