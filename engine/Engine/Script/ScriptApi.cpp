#include "Engine/Script/ScriptApi.h"

#include "Engine/Core/Text.h"
#include "Engine/Script/ScriptBind.h"
#include "Engine/Script/ScriptEvents.h"
#include "Engine/Script/ScriptObjects.h"

#include <algorithm>
#include <format>

namespace Engine
{

std::string ApiEntry::Describe() const
{
	std::string text = Name;
	if (!Owner.empty())
	{
		std::string owner = Owner;
		if (Kind == ApiKind::Method || Kind == ApiKind::Field) // Of a thing: entity:Destroy()
			owner =
				Owner == "Script" ? "self" : std::string(1, static_cast<char>(Owner[0] - 'A' + 'a')) + Owner.substr(1);
		text = owner + (Kind == ApiKind::Method || Kind == ApiKind::Callback ? ":" : ".") + Name;
	}
	if (Kind == ApiKind::Field)
		return text;
	text += "(";
	for (size_t i = 0; i < Parameters.size(); i++)
		text += (i ? ", " : "") + Parameters[i].Name + (Parameters[i].IsOptional ? "?" : "");
	return text + ")";
}

const ApiEntry* ScriptApi::Find(std::string_view owner, std::string_view name) const
{
	const auto found = std::ranges::find_if(
		Entries, [&](const ApiEntry& entry) { return entry.Name == name && entry.Owner == owner; });
	return found == Entries.end() ? nullptr : &*found;
}

const ScriptApi& GetScriptApi()
{
	static const ScriptApi* const s_Api = []
	{
		static ScriptApi s_Made;
		ApiBuilder builder(s_Made);
		AddScriptApi(builder);
		AddWorldApi(builder);
		AddComponentApi(builder);
		AddGameApi(builder);
		AddPhysicsApi(builder);
		AddSoundApi(builder);
		AddInterfaceApi(builder);
		AddMathApi(builder);
		// What a state has of Lua, see ScriptState::OpenLibraries.
		s_Made.FromLua = {"assert", "error", "getmetatable", "ipairs", "next", "pairs", "pcall", "print", "rawequal",
			"rawget", "rawlen", "rawset", "require", "select", "setmetatable", "tonumber", "tostring", "type", "xpcall",
			"_VERSION", "coroutine", "math", "string", "table", "utf8"};
		std::erase_if(s_Made.Owners, [](const ApiOwner& owner) { return owner.Name.empty() && owner.Note.empty(); });
		return &s_Made;
	}();
	return *s_Api;
}

namespace Detail
{

std::string DescribeWrongArgument(lua_State* L, const ApiEntry& entry, size_t index, int stackIndex)
{
	if (entry.Kind == ApiKind::Method && index == 0)
		return "has to be called with a colon: " + entry.Describe();
	const ApiParameter& parameter =
		entry.Parameters[index - (entry.Kind == ApiKind::Method || entry.Kind == ApiKind::Field)];
	const char first = parameter.Type[0];
	const std::string_view vowels = "aeiouAEIOU";
	return std::format("{} has to be {} {}, not {}", parameter.Name,
		vowels.find(first) == std::string_view::npos ? "a" : "an", parameter.Type, DescribeAt(L, stackIndex));
}

int RaiseFailure(lua_State* L, const ApiEntry& entry, const ScriptFailure& failure)
{
	const std::string name =
		entry.Owner == "Script" || entry.Owner.empty() ? entry.Name : entry.Owner + "." + entry.Name;
	return luaL_error(L, "%s: %s", name.c_str(), failure.Message.c_str());
}

} // namespace Detail

// ---------------------------------------------------------------------------------------------------------------------

// Pushes a table with what an owner has: a function, or the ApiEntry of a field.
static void PushMembers(lua_State* L, std::string_view owner)
{
	lua_newtable(L);
	for (const ApiEntry& entry : GetScriptApi().Entries)
	{
		if (entry.Owner != owner || entry.Kind == ApiKind::Function || !entry.Call)
			continue;
		if (entry.Kind == ApiKind::Field)
			lua_pushlightuserdata(L, const_cast<ApiEntry*>(&entry));
		else
			PushFunction(L, entry.Call);
		lua_setfield(L, -2, entry.Name.c_str());
	}
}

void OpenScriptApi(lua_State* L)
{
	const int globals = lua_gettop(L);
	const ScriptApi& api = GetScriptApi();
	for (const ApiEntry& entry : api.Entries)
	{
		if (entry.Kind != ApiKind::Function)
			continue;
		if (entry.Owner.empty())
			lua_pushvalue(L, globals);
		else if (lua_getfield(L, globals, entry.Owner.c_str()) != LUA_TTABLE)
		{
			lua_pop(L, 1);
			lua_newtable(L);
			lua_pushvalue(L, -1);
			lua_setfield(L, globals, entry.Owner.c_str());
		}
		PushFunction(L, entry.Call);
		lua_setfield(L, -2, entry.Name.c_str());
		lua_pop(L, 1);
	}
	for (const ApiOwner& owner : api.Owners)
	{
		if (owner.Is == ApiOwner::Kind::Table || owner.Is == ApiOwner::Kind::Open)
			continue;
		PushMembers(L, owner.Name);
		if (owner.Is == ApiOwner::Kind::Script)
			lua_rawseti(L, LUA_REGISTRYINDEX, s_ScriptBaseKey);
		else if (owner.Is == ApiOwner::Kind::Component)
			AddComponentMembers(L, owner.Name);
		else
			OpenObject(L, owner.Name);
	}
	for (const char* name : {"coroutine", "string", "table", "utf8", "math", "Rotation"})
		SealTable(L, globals, name);
	for (const ApiOwner& owner : api.Owners)
		if (owner.Is == ApiOwner::Kind::Table && !owner.Name.empty() && owner.Name != "math")
			SealTable(L, globals, owner.Name);
}

} // namespace Engine
