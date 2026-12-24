#pragma once
// Values on their way between C++ and Lua. Numbers, texts, vectors, rotations, assets and entities are values in Lua:
// they cannot be changed, only replaced. What is wrong with one from a script is thrown as a ScriptFailure.
#include "Engine/Reflect/Value.h"
#include "Engine/Script/ScriptState.h"

#include <string>
#include <string_view>

namespace Engine
{

struct ComponentType;

enum class ObjectKind : uint32_t
{
	Vector = 0x6C750001, // All that scripts have beside Lua's own types begins with one of these.
	Rotation,
	Asset,
	Part, // Of a component: itself, a struct or a list in it.
	Timer,
	Sound,
	Count
};

struct LuaObject
{
	ObjectKind Kind;
};
struct LuaVector : LuaObject
{
	uint8_t Count = 3;
	bool IsColor = false; // Only for how the values of a script are shown.
	vec4 Value{0.0f};
};
struct LuaRotation : LuaObject
{
	quat Value{1.0f, 0.0f, 0.0f, 0.0f};
};
struct LuaAsset : LuaObject
{
	AssetId Id;
};
struct LuaTimer : LuaObject
{
	uint64_t Number = 0;
};
struct LuaSound : LuaObject
{
	uint64_t Number = 0;
};

// A place in a component. It names the entity and the way there, not an address: components move, lists shrink.
struct LuaPart : LuaObject
{
	static constexpr uint32_t MostSteps = 7;
	Entity At = Entity::None;
	uint32_t StepCount = 0;
	const ComponentType* Component = nullptr;
	uint32_t Steps[MostSteps]{}; // Of a struct the number of the field, of a list that of the element, from 0.
};

// Where the registry keeps what is ours. luaL_ref takes the numbers from 1 up.
// Lua and sol2 look at -1 and -2 themselves when they mean nothing, so those have to stay empty.
inline constexpr int s_AssetTable = -3; // Every asset that scripts hold.
inline constexpr int KeyOf(ObjectKind kind)
{
	return -10 - static_cast<int>(static_cast<uint32_t>(kind) & 0xFF);
}

template <class T>
T& NewObject(lua_State* L, ObjectKind kind) // On the stack.
{
	T* object = new (lua_newuserdatauv(L, sizeof(T), 0)) T;
	object->Kind = kind;
	lua_rawgeti(L, LUA_REGISTRYINDEX, KeyOf(kind));
	lua_setmetatable(L, -2);
	return *object;
}
// Takes the table on top of the stack as what all objects of this kind can do.
void SetObjectTable(lua_State* L, ObjectKind kind);

template <class T>
T* ObjectAt(lua_State* L, int index, ObjectKind kind) // Null: something else is there.
{
	if (lua_type(L, index) != LUA_TUSERDATA)
		return nullptr;
	auto* object = static_cast<LuaObject*>(lua_touserdata(L, index));
	return object->Kind == kind ? static_cast<T*>(object) : nullptr;
}

void PushVector(lua_State* L, const vec4& value, int count, bool isColor = false);
inline void PushVector(lua_State* L, const vec2& value)
{
	PushVector(L, vec4(value, 0, 0), 2);
}
inline void PushVector(lua_State* L, const vec3& value)
{
	PushVector(L, vec4(value, 0), 3);
}
void PushRotation(lua_State* L, const quat& value);
void PushAsset(lua_State* L, AssetId asset);  // Nil for none. The same asset is always the same object.
void PushEntity(lua_State* L, Entity entity); // Nil for none.
bool IsEntity(lua_State* L, int index);
Entity EntityAt(lua_State* L, int index); // None if there is none.
// Of an entity that is there; fails for one that is gone.
Entity LivingEntityAt(lua_State* L, int index);

// "a Vec3", "nil", "the text \"left\"": for messages.
std::string DescribeAt(lua_State* L, int index);

// What messages call a value. It is put together only when there is something to say.
struct ValueName
{
	std::string_view Owner;
	std::string_view Name = {};
	std::string Text() const
	{
		return Name.empty() ? std::string(Owner) : std::string(Owner) + "." + std::string(Name);
	}
};

// Fails if it is not UTF-8, or longer than any text a game has a use for.
void ExpectText(std::string_view text, const ValueName& name);

// Puts a copy on the stack: structs and lists become tables.
void PushValue(lua_State* L, const Type& type, const void* value);
// Sets `value` or fails and leaves it as it was.
void ReadValue(lua_State* L, int index, const Type& type, void* value, const Field* field, const ValueName& name);

void PushJson(lua_State* L, const Json& value);
// `type` says what is wanted there, so that assets can be named by their paths. Null: nobody knows. Tables are read as
// they lie there, without asking the functions of a metatable.
Json ToJson(lua_State* L, int index, const Type* type, const Field* field, const ValueName& name);

// An asset by its path, "Models/Crate.glb" or "Models/Crate.glb/Lid" for a part of it, by the name of one that the
// engine brings, "Cube", or by its id. An empty kind: any.
AssetId FindAsset(const AssetDatabase& assets, std::string_view text, std::string_view kind);
void ExpectKind(const AssetDatabase& assets, AssetId asset, std::string_view kind);

} // namespace Engine
