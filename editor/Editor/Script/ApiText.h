#pragma once
// What scripts can do, in words: the reference for people (docs/LUA_API.md), the hints with which text editors complete
// names, and the answers for agents. All of it is made from what is bound, so it cannot say anything else.
#include "Engine/Core/Json.h"
#include "Engine/Core/Result.h"
#include "Engine/Script/ScriptApi.h"
#include "Engine/Script/ScriptFunction.h"

#include <filesystem>
#include <string>
#include <string_view>

namespace Engine
{
class ComponentRegistry;
}

namespace Engine::Editor
{

// "Physics.CastRay(from: Vec3, direction: Vec3, length: number, options?: PhysicsOptions): Hit?"
std::string SignatureOf(const ApiEntry& entry);

// Plugins["example.wind"].Blow{ Strength: number, At: Vec3 }: Damage
std::string SignatureOf(const ScriptFunction& function);

// With an empty text everything there is, by name only. Else all that has to do with it, with notes and fields.
// `functions` are those of plugins.
Json DescribeApi(std::string_view find, const std::vector<ScriptFunction>& functions);

// Markdown.
std::string WriteApiReference(const ComponentRegistry& components);
// Lua with the annotations of LuaLS, the language server that most text editors use.
std::string WriteApiHints(const ComponentRegistry& components, const std::vector<ScriptFunction>& functions);
// Puts these where that server finds them in a project, and says whether anything was new. Settings that somebody has
// made for it already stay as they are.
Result<bool> WriteHintFiles(const std::filesystem::path& project, const ComponentRegistry& components,
	const std::vector<ScriptFunction>& functions);

} // namespace Engine::Editor
