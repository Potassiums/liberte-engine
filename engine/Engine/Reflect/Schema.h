#pragma once
// Described types as JSON Schema (draft 2020-12), the form in which agents and other programs expect to be told what
// is valid. What FromJson takes the schema allows and the other way round, but for Type::Check, which only code can
// say.
#include "Engine/Reflect/Type.h"

namespace Engine
{

Json MakeSchema(const Type& type, const Field* field = nullptr);

} // namespace Engine
