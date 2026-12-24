#pragma once
// What scripts can call, described where it is bound (ScriptBind.h). The reference in docs/LUA_API.md, the hints for
// text editors and what an agent is told are all made from this, so none of them can say anything else than what is
// there.
#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

struct lua_State;

namespace Engine
{

struct Type;

struct ApiParameter
{
	std::string Name;
	std::string Type; // "Vec3", "Entity", "list of Entity", "function".
	bool IsOptional = false;
	const Engine::Type* Fields = nullptr; // Of a table with certain fields: which these are.
};

enum class ApiKind : uint8_t
{
	Function, // Input.IsDown("Jump")
	Method,   // entity:Destroy()
	Field,    // entity.Name
	Callback, // A script has it, and the engine calls it.
};

struct ApiEntry
{
	ApiKind Kind = ApiKind::Function;
	std::string Owner; // "Input", "Entity", "Body". Empty: a name of its own, as Vec3.
	std::string Name;
	std::vector<ApiParameter> Parameters;
	std::string Returns;                  // The type, or of a field what it is. Empty: nothing.
	const Type* ReturnedFields = nullptr; // If that is a table with certain fields, or a list of such.
	std::string Note;
	bool CanSet = false; // Of a field.

	// --- for the engine ---
	int (*Call)(lua_State*) = nullptr; // Of a field: reads it.
	int (*Set)(lua_State*) = nullptr;
	// How often it was called in this program: tests want to know. Null for what is only a value.
	const uint64_t* Calls = nullptr;
	const uint64_t* SetCalls = nullptr;

	// "Input.IsDown(action)", "entity:Destroy()"
	std::string Describe() const;
};

struct ApiOwner
{
	enum class Kind : uint8_t
	{
		Table,     // Functions under a name that all scripts see.
		Object,    // What a value of this type can do.
		Component, // What a component has beside its fields.
		Script,    // What every script has.
		Open,      // A table that scripts fill themselves.
	};
	std::string Name;
	Kind Is = Kind::Table;
	std::string Note;
};

struct ScriptApi
{
	std::vector<ApiOwner> Owners; // In the order of the reference.
	std::deque<ApiEntry> Entries; // Stay where they are.
	// Of Lua's own libraries, what is there: "string.format". Its manual tells about them.
	std::vector<std::string> FromLua;

	const ApiEntry* Find(std::string_view owner, std::string_view name) const;
};
const ScriptApi& GetScriptApi();

// Puts all of it into the table on top of the stack, which has Lua's own libraries.
void OpenScriptApi(lua_State* L);

} // namespace Engine
