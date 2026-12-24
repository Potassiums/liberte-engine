#pragma once
// How scripts reach what is in the things they hold: position.x, entity.Body, body.Velocity = ...
#include "Engine/Script/ScriptConvert.h"

#include <string>
#include <string_view>

namespace Engine
{

// In the registry, beside those of ScriptConvert.h.
inline constexpr int s_ScriptBaseKey = -4;       // What every script has.
inline constexpr int s_ComponentTypesKey = -5;   // By their names: which components entities can have.
inline constexpr int s_ComponentMembersKey = -6; // By their names: what they have beside their fields.
inline constexpr int s_TypeMembersKey = -7;      // By Type*: what can be reached in a value of it.

// Takes the table of members on top of the stack as what objects of this name can do: "Entity", "Vector".
void OpenObject(lua_State* L, const std::string& name);
// The same for one component.
void AddComponentMembers(lua_State* L, const std::string& name);
// Asking a table of functions for one that it does not have is an error that says so.
void SealTable(lua_State* L, int globals, const std::string& name);

} // namespace Engine
