#pragma once
// What plugins let scripts call: Plugins["example.wind"].Blow{ Strength = 3 }.
#include "Engine/Core/Result.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

struct lua_State;

namespace Engine
{

class AssetDatabase;
class AudioWorld;
class InputReader;
class InterfacePlay;
class PhysicsWorld;
class PrefabBook;
class World;
struct Type;

struct ScriptParts // Of a game. They have to be there for as long as its scripts are.
{
	World& Content;
	AssetDatabase& Assets;
	const InputReader& Input;
	InterfacePlay& Interface;
	const PhysicsWorld& Physics;
	AudioWorld& Audio;
	PrefabBook& Prefabs;
};

struct ScriptFunction
{
	std::string Name;
	std::string Owner; // The plugin's id.
	std::string Note;
	const Type* Arguments = nullptr; // A described struct. Null: it takes nothing.
	const Type* Answer = nullptr;    // Likewise.
	std::function<Result<void>(
		const ScriptParts& parts, float seconds, uint64_t step, const void* arguments, void* answer)>
		Run;

	std::string Describe() const; // Plugins["example.wind"].Blow
};

// Puts them into the table on top of the stack, as `Plugins`. They have to stay where they are for as long as Lua does.
void OpenPluginFunctions(lua_State* L, const std::vector<ScriptFunction>& functions);

} // namespace Engine
