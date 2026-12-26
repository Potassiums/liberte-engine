#pragma once
// What the table is like that a script returns: which of its functions the engine calls, and what it wants to be given.
#include "Engine/Script/Script.h"
#include "Engine/Script/ScriptState.h"

#include <array>

namespace Engine
{

enum class ScriptCallback : uint8_t
{
	Create,
	FixedUpdate,
	OnTouch,
	OnTouchEnd,
	OnJointBreak,
	OnEvent,
	OnClick,
	Update,
	OnReload,
	Destroy,
	Count,
};
inline constexpr size_t s_CallbackCount = static_cast<size_t>(ScriptCallback::Count);
const char* NameOf(ScriptCallback callback);
uint64_t& CallsOf(ScriptCallback callback); // As ApiEntry::Calls.

struct ScriptOutline
{
	std::vector<ScriptValueInfo> Values;
	std::array<bool, s_CallbackCount> Has{};
	std::vector<std::string> Hints; // What is probably a mistake: a function "OnTuch".

	bool IsAnything() const; // Whether an entity has any use for it. Otherwise it is there for other scripts only.
};

// Of the table at `index` on the stack of the current thread. The error names the file only.
Result<ScriptOutline> ReadOutline(ScriptState& state, int index, const std::string& path);

// Puts a value of a script on the stack.
void PushScriptValue(lua_State* L, const ScriptValueInfo& info, const Json& value);

} // namespace Engine
