#include "Engine/Script/ScriptObjects.h"

#include "Engine/Core/Text.h"
#include "Engine/Script/ScriptApi.h"
#include "Engine/Script/ScriptBind.h"

#include <algorithm>
#include <array>
#include <format>
#include <type_traits>

namespace Engine
{

namespace
{

// Runs what may fail on behalf of Lua itself, not of a function with a name.
template <class Run>
int Guard(lua_State* L, Run&& run)
{
	std::string problem;
	try
	{
		const ScriptState::Calling calling(L);
		return run();
	}
	catch (const ScriptFailure& failure)
	{
		problem = failure.Message;
	}
	return luaL_error(L, "%s", problem.c_str());
}

void AppendNames(lua_State* L, int table, std::vector<std::string>& names)
{
	lua_pushnil(L);
	while (lua_next(L, table))
	{
		if (lua_type(L, -2) == LUA_TSTRING)
			names.emplace_back(lua_tostring(L, -2));
		lua_pop(L, 1);
	}
}

// What somebody means who comes from another engine.
std::string Translate(std::string_view name)
{
	static constexpr std::array<std::pair<const char*, const char*>, 24> s_Words = {{{"Lerp", "Mix"}, {"Slerp", "Mix"},
		{"Magnitude", "Length"}, {"Normalize", "Normalized"}, {"Unit", "Normalized"}, {"Translation", "Position"},
		{"GetComponent", "entity.Body, by the component's name"}, {"AddComponent", "Add"}, {"Instantiate", "Copy"},
		{"Raycast", "CastRay"}, {"AddForce", "Force"}, {"AddImpulse", "Push"}, {"ApplyImpulse", "Push"},
		{"ApplyForce", "Force"}, {"Delete", "Destroy"}, {"Clone", "Copy"}, {"GetKeyDown", "WasPressed"},
		{"GetButtonDown", "WasPressed"}, {"GetKeyUp", "WasReleased"}, {"GetButtonUp", "WasReleased"},
		{"GetKey", "IsDown, or Control for a key itself"}, {"GetButton", "IsDown"}, {"GetAxis", "Value"},
		{"MousePosition", "Pointer"}}};
	for (const auto& [theirs, ours] : s_Words)
		if (IsSameName(name, theirs))
			return std::format(" Here that is {}", ours);
	return {};
}

[[noreturn]] void FailUnknown(lua_State* L, std::string_view owner, std::vector<std::string> known)
{
	const std::string name = lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : DescribeAt(L, 2);
	std::ranges::sort(known);
	std::string hint = Translate(name);
	if (hint.empty())
		hint = Suggest(name, known);
	if (known.empty())
		hint = " There is nothing in it";
	else if (hint.empty() && known.size() <= 40)
		hint = " It has " + JoinWords(known);
	FailScript(std::format("{} has no '{}'.{}", owner, name, hint));
}

// Of a member that lies on top of the stack: a function, or a field to be read from the object at 1.
int GiveMember(lua_State* L)
{
	if (lua_type(L, -1) != LUA_TLIGHTUSERDATA)
		return 1;
	const auto* entry = static_cast<const ApiEntry*>(lua_touserdata(L, -1));
	lua_settop(L, 1);
	return entry->Call(L);
}

// Upvalues: the members, and what the object is called.
int IndexObject(lua_State* L)
{
	lua_settop(L, 2);
	lua_pushvalue(L, 2);
	if (lua_rawget(L, lua_upvalueindex(1)) != LUA_TNIL)
		return GiveMember(L);
	return Guard(L,
		[&]() -> int
		{
			std::vector<std::string> known;
			AppendNames(L, lua_upvalueindex(1), known);
			FailUnknown(L, lua_tostring(L, lua_upvalueindex(2)), std::move(known));
		});
}

int SetObject(lua_State* L)
{
	lua_settop(L, 3);
	lua_pushvalue(L, 2);
	const ApiEntry* entry = nullptr;
	if (lua_rawget(L, lua_upvalueindex(1)) == LUA_TLIGHTUSERDATA)
		entry = static_cast<const ApiEntry*>(lua_touserdata(L, -1));
	if (entry && entry->Set)
	{
		lua_settop(L, 3);
		lua_remove(L, 2);
		return entry->Set(L);
	}
	return Guard(L,
		[&]() -> int
		{
			const std::string owner = lua_tostring(L, lua_upvalueindex(2));
			if (owner == "Vector" || owner == "Rotation")
				FailScript(std::format("{} is a value like a number: it cannot be changed, only replaced. Write {}",
					DescribeAt(L, 1),
					owner == "Vector" ? "position = position:With{ y = 3 }"
									  : "transform.Rotation = Rotation.Degrees(0, 90, 0)"));
			if (!lua_isnil(L, -1))
				FailScript(std::format("{} of {} cannot be set", lua_tostring(L, 2), owner));
			std::vector<std::string> known;
			AppendNames(L, lua_upvalueindex(1), known);
			if (owner == "Entity" && lua_type(L, 2) == LUA_TSTRING)
			{
				lua_rawgeti(L, LUA_REGISTRYINDEX, s_ComponentTypesKey);
				if (lua_getfield(L, -1, lua_tostring(L, 2)) != LUA_TNIL)
					FailScript(
						std::format("a component comes with entity:Add(\"{0}\") and goes with entity:Remove(\"{0}\"). "
									"What is in it is set as entity.{0}.Name = value",
							lua_tostring(L, 2)));
				if (!lua_isnil(L, 3))
					FailScript(std::format(
						"an entity has no '{}'. What a script has to remember belongs into self", lua_tostring(L, 2)));
			}
			FailUnknown(L, owner, std::move(known));
		});
}

int Concatenate(lua_State* L)
{
	luaL_tolstring(L, 1, nullptr);
	luaL_tolstring(L, 2, nullptr);
	lua_concat(L, 2);
	return 1;
}

// --- vectors and rotations -------------------------------------------------------------------------------------------

int IndexVector(lua_State* L)
{
	const LuaVector& vector = *static_cast<const LuaVector*>(lua_touserdata(L, 1));
	size_t length = 0;
	const char* name = lua_type(L, 2) == LUA_TSTRING ? lua_tolstring(L, 2, &length) : nullptr;
	if (length == 1)
	{
		int at = -1;
		switch (*name)
		{
		case 'x':
		case 'r':
			at = 0;
			break;
		case 'y':
		case 'g':
			at = 1;
			break;
		case 'z':
		case 'b':
			at = 2;
			break;
		case 'w':
		case 'a':
			at = 3;
			break;
		default:
			break;
		}
		if (at >= 0 && at < vector.Count)
		{
			lua_pushnumber(L, vector.Value[at]);
			return 1;
		}
	}
	return IndexObject(L);
}

enum class Operation
{
	Add,
	Subtract,
	Multiply,
	Divide,
};

template <Operation O>
vec4 Combine(const vec4& a, const vec4& b)
{
	if constexpr (O == Operation::Add)
		return a + b;
	else if constexpr (O == Operation::Subtract)
		return a - b;
	else if constexpr (O == Operation::Multiply)
		return a * b;
	else
		return a / b;
}

template <Operation O>
int Calculate(lua_State* L)
{
	const LuaVector* a = ObjectAt<LuaVector>(L, 1, ObjectKind::Vector);
	const LuaVector* b = ObjectAt<LuaVector>(L, 2, ObjectKind::Vector);
	if (a && b && a->Count == b->Count)
	{
		PushVector(L, Combine<O>(a->Value, b->Value), a->Count, a->IsColor || b->IsColor);
		return 1;
	}
	// With a number: twice as long. Adding one to a vector is nearly always a mistake.
	constexpr bool isScale = O == Operation::Multiply || O == Operation::Divide;
	if (isScale && a && lua_type(L, 2) == LUA_TNUMBER)
	{
		PushVector(L, Combine<O>(a->Value, vec4(static_cast<float>(lua_tonumber(L, 2)))), a->Count, a->IsColor);
		return 1;
	}
	if (O == Operation::Multiply && b && lua_type(L, 1) == LUA_TNUMBER)
	{
		PushVector(L, b->Value * static_cast<float>(lua_tonumber(L, 1)), b->Count, b->IsColor);
		return 1;
	}
	if constexpr (O == Operation::Multiply)
	{
		const LuaRotation* turn = ObjectAt<LuaRotation>(L, 1, ObjectKind::Rotation);
		const LuaRotation* other = ObjectAt<LuaRotation>(L, 2, ObjectKind::Rotation);
		if (turn && other)
		{
			PushRotation(L, glm::normalize(turn->Value * other->Value));
			return 1;
		}
		if (turn && b && b->Count == 3)
		{
			PushVector(L, turn->Value * vec3(b->Value));
			return 1;
		}
	}
	return Guard(L,
		[&]() -> int
		{
			static constexpr const char* s_Words[] = {"added to", "subtracted from", "multiplied with", "divided by"};
			constexpr bool isTurned = O == Operation::Add || O == Operation::Subtract; // "2 cannot be added to 1"
			FailScript(std::format("{} cannot be {} {}", DescribeAt(L, isTurned ? 2 : 1), s_Words[static_cast<int>(O)],
				DescribeAt(L, isTurned ? 1 : 2)));
		});
}

int Negate(lua_State* L)
{
	const LuaVector& vector = *static_cast<const LuaVector*>(lua_touserdata(L, 1));
	PushVector(L, -vector.Value, vector.Count, vector.IsColor);
	return 1;
}

int IsEqualVector(lua_State* L)
{
	const LuaVector* a = ObjectAt<LuaVector>(L, 1, ObjectKind::Vector);
	const LuaVector* b = ObjectAt<LuaVector>(L, 2, ObjectKind::Vector);
	lua_pushboolean(L, a && b && a->Count == b->Count && a->Value == b->Value);
	return 1;
}

int IsEqualRotation(lua_State* L)
{
	const LuaRotation* a = ObjectAt<LuaRotation>(L, 1, ObjectKind::Rotation);
	const LuaRotation* b = ObjectAt<LuaRotation>(L, 2, ObjectKind::Rotation);
	lua_pushboolean(L, a && b && a->Value == b->Value);
	return 1;
}

int DescribeVector(lua_State* L)
{
	const LuaVector& vector = *static_cast<const LuaVector*>(lua_touserdata(L, 1));
	std::string text = "(";
	for (int i = 0; i < vector.Count; i++)
		text += std::format("{}{}", i ? ", " : "", vector.Value[i]);
	text += ")";
	lua_pushlstring(L, text.data(), text.size());
	return 1;
}

int DescribeRotation(lua_State* L)
{
	const vec3 degrees = ToEulerDegrees(static_cast<const LuaRotation*>(lua_touserdata(L, 1))->Value);
	const std::string text = std::format("({}, {}, {} degrees)", degrees.x, degrees.y, degrees.z);
	lua_pushlstring(L, text.data(), text.size());
	return 1;
}

// --- assets, timers, sounds ------------------------------------------------------------------------------------------

int DescribeAsset(lua_State* L)
{
	const AssetEntry* entry = ScriptState::Of(L).Assets().Find(static_cast<const LuaAsset*>(lua_touserdata(L, 1))->Id);
	std::string text = "an asset that is gone";
	if (entry)
		text = entry->Path.empty() ? entry->Name : entry->Whole ? entry->Path + "/" + entry->Name : entry->Path;
	lua_pushlstring(L, text.data(), text.size());
	return 1;
}

int DescribeOther(lua_State* L)
{
	const std::string text = DescribeAt(L, 1);
	lua_pushlstring(L, text.data(), text.size());
	return 1;
}

int IsSameNumber(lua_State* L)
{
	static_assert(sizeof(LuaTimer) == sizeof(LuaSound));
	const LuaTimer* a = ObjectAt<LuaTimer>(L, 1, ObjectKind::Timer);
	const LuaTimer* b = ObjectAt<LuaTimer>(L, 2, ObjectKind::Timer);
	const LuaSound* c = ObjectAt<LuaSound>(L, 1, ObjectKind::Sound);
	const LuaSound* d = ObjectAt<LuaSound>(L, 2, ObjectKind::Sound);
	lua_pushboolean(L, (a && b && a->Number == b->Number) || (c && d && c->Number == d->Number));
	return 1;
}

// --- entities --------------------------------------------------------------------------------------------------------

int IndexEntity(lua_State* L) // Upvalue 3: the components there can be.
{
	lua_settop(L, 2);
	lua_pushvalue(L, 2);
	if (lua_rawget(L, lua_upvalueindex(3)) == LUA_TLIGHTUSERDATA)
	{
		const auto* type = static_cast<const ComponentType*>(lua_touserdata(L, -1));
		return Guard(L,
			[&]
			{
				const Entity entity = LivingEntityAt(L, 1);
				const ScriptGame& game = ScriptState::Of(L).Game();
				if (game.Content().TryGet(entity, *type))
					game.PushPart(L, entity, *type);
				else
					lua_pushnil(L);
				return 1;
			});
	}
	lua_pushvalue(L, 2);
	if (lua_rawget(L, lua_upvalueindex(1)) != LUA_TNIL)
		return GiveMember(L);
	return Guard(L,
		[&]() -> int
		{
			std::vector<std::string> known;
			AppendNames(L, lua_upvalueindex(1), known);
			AppendNames(L, lua_upvalueindex(3), known);
			FailUnknown(L, "an entity", std::move(known));
		});
}

int DescribeEntity(lua_State* L)
{
	std::string text = "an entity";
	const ScriptState& state = ScriptState::Of(L);
	if (state.IsPlaying() && !state.IsLoading())
	{
		const World& world = state.Game().Content();
		const Entity entity = EntityAt(L, 1);
		text = world.IsAlive(entity) ? std::format("entity \"{}\"", world.NameOf(entity)) : "an entity that is gone";
	}
	lua_pushlstring(L, text.data(), text.size());
	return 1;
}

// --- components and what is in them ----------------------------------------------------------------------------------

LuaPart& PartAt(lua_State* L)
{
	LuaPart* part = ObjectAt<LuaPart>(L, 1, ObjectKind::Part);
	if (!part)
		FailScript("a component was expected, not " + DescribeAt(L, 1));
	return *part;
}

bool IsLived(TypeKind kind) // Whether scripts get the thing itself, not a copy of it.
{
	return kind == TypeKind::Struct || kind == TypeKind::List;
}

void PushPlace(lua_State* L, const LuaPart& part, uint32_t step, const Type& type, const void* value)
{
	if (!IsLived(type.Kind))
	{
		PushValue(L, type, value);
		return;
	}
	if (part.StepCount == LuaPart::MostSteps)
		FailScript("this lies too deep in the component. component:ToTable() gives a copy of everything");
	LuaPart inner = part;
	inner.Steps[inner.StepCount++] = step;
	NewObject<LuaPart>(L, ObjectKind::Part) = inner;
}

// What can be reached in a struct: by name the number of a field, or a member.
void PushTypeMembers(lua_State* L, const Type& type, const LuaPart& part)
{
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_TypeMembersKey);
	const void* key = part.StepCount == 0 ? static_cast<const void*>(part.Component) : &type;
	if (lua_rawgetp(L, -1, key) != LUA_TTABLE)
	{
		lua_pop(L, 1);
		lua_newtable(L);
		const int made = lua_gettop(L);
		const auto take = [&] // All that is in the table on top.
		{
			lua_pushnil(L);
			while (lua_next(L, -2))
			{
				lua_pushvalue(L, -2);
				lua_insert(L, -2);
				lua_rawset(L, made);
			}
			lua_pop(L, 1);
		};
		lua_rawgeti(L, LUA_REGISTRYINDEX, KeyOf(ObjectKind::Part));
		lua_getfield(L, -1, "Members");
		lua_remove(L, -2);
		take();
		if (part.StepCount == 0)
		{
			lua_rawgeti(L, LUA_REGISTRYINDEX, s_ComponentMembersKey);
			if (lua_getfield(L, -1, part.Component->Name.c_str()) == LUA_TTABLE)
				take();
			else
				lua_pop(L, 1);
			lua_pop(L, 1);
		}
		for (size_t i = 0; i < type.Fields.size(); i++)
		{
			lua_pushinteger(L, static_cast<lua_Integer>(i));
			lua_setfield(L, made, type.Fields[i].Name.c_str());
		}
		lua_pushvalue(L, made);
		lua_rawsetp(L, made - 1, key);
	}
	lua_remove(L, -2);
}

std::string NameOf(const LuaPart& part)
{
	std::string name = part.Component->Name;
	const Type* type = &part.Component->Description;
	for (uint32_t i = 0; i < part.StepCount; i++)
		if (type->Kind == TypeKind::List)
		{
			name += std::format("[{}]", part.Steps[i] + 1);
			type = type->Element;
		}
		else
		{
			name += "." + type->Fields[part.Steps[i]].Name;
			type = type->Fields[part.Steps[i]].ValueType;
		}
	return name;
}

int IndexPart(lua_State* L)
{
	lua_settop(L, 2);
	const ApiEntry* field = nullptr;
	const int count = Guard(L,
		[&]() -> int
		{
			const LuaPart part = PartAt(L);
			const ScriptGame::Place place = ScriptState::Of(L).Game().Locate(part);
			if (place.ValueType->Kind == TypeKind::List)
			{
				if (lua_type(L, 2) == LUA_TNUMBER)
				{
					const lua_Integer index = lua_tointeger(L, 2);
					if (index < 1 || static_cast<size_t>(index) > place.ValueType->ListCount(place.Value))
						lua_pushnil(L);
					else
						PushPlace(L, part, static_cast<uint32_t>(index - 1), *place.ValueType->Element,
							place.ValueType->ListAt(place.Value, static_cast<size_t>(index - 1)));
					return 1;
				}
				lua_rawgeti(L, LUA_REGISTRYINDEX, KeyOf(ObjectKind::Part));
				lua_getfield(L, -1, "ListMembers");
				lua_pushvalue(L, 2);
				if (lua_rawget(L, -2) != LUA_TNIL)
					return 1;
				std::vector<std::string> known;
				AppendNames(L, lua_gettop(L) - 1, known);
				FailUnknown(L, NameOf(part) + " is a list and", std::move(known));
			}
			PushTypeMembers(L, *place.ValueType, part);
			lua_pushvalue(L, 2);
			switch (lua_rawget(L, -2))
			{
			case LUA_TNUMBER:
			{
				const auto index = static_cast<uint32_t>(lua_tointeger(L, -1));
				const Field& at = place.ValueType->Fields[index];
				if (at.IsColor && at.ValueType->Kind == TypeKind::Vector)
				{
					vec4 color(0.0f);
					std::memcpy(&color, static_cast<const std::byte*>(place.Value) + at.Offset, at.ValueType->Size);
					PushVector(L, color, at.ValueType->Count, true);
				}
				else
					PushPlace(L, part, index, *at.ValueType, static_cast<const std::byte*>(place.Value) + at.Offset);
				return 1;
			}
			case LUA_TLIGHTUSERDATA:
				field = static_cast<const ApiEntry*>(lua_touserdata(L, -1));
				return 0;
			case LUA_TNIL:
				break;
			default:
				return 1;
			}
			std::vector<std::string> known;
			AppendNames(L, lua_gettop(L) - 1, known);
			FailUnknown(L, NameOf(part), std::move(known));
		});
	if (!field)
		return count;
	lua_settop(L, 1);
	return field->Call(L);
}

// Writes the value at `index` and asks every struct around it whether it still makes sense.
void WritePart(lua_State* L, int index, const LuaPart& part, const ScriptGame::Place& place, const std::string& name)
{
	ScriptGame& game = ScriptState::Of(L).Game();
	std::vector<std::pair<const Type*, const void*>> around; // Few types have a check, so this is mostly empty.
	LuaPart outer = part;
	for (outer.StepCount = 0;; outer.StepCount++)
	{
		const ScriptGame::Place at = game.Locate(outer);
		if (at.ValueType->Kind == TypeKind::Struct && at.ValueType->Check)
			around.push_back({at.ValueType, at.Value});
		if (outer.StepCount == part.StepCount)
			break;
	}
	if (around.empty())
	{
		ReadValue(L, index, *place.ValueType, place.Value, place.Limits, {name});
		return;
	}
	AnyValue before(*place.ValueType, place.Value);
	ReadValue(L, index, *place.ValueType, place.Value, place.Limits, {name});
	for (const auto& [type, value] : around)
		if (const Result<void> good = type->Check(value); !good)
		{
			place.ValueType->MoveAssign(place.Value, before.Data());
			FailScript(
				std::format("{}: {}. component:Change{{ ... }} sets several at once", name, good.GetError().Message));
		}
}

int SetPart(lua_State* L)
{
	lua_settop(L, 3);
	const ApiEntry* field = nullptr;
	Guard(L,
		[&]() -> int
		{
			ScriptGame& game = ScriptState::Of(L).Game();
			const LuaPart part = PartAt(L);
			const ScriptGame::Place place = game.Locate(part);
			if (place.ValueType->Kind == TypeKind::List)
			{
				const size_t count = place.ValueType->ListCount(place.Value);
				const lua_Integer index = lua_type(L, 2) == LUA_TNUMBER ? lua_tointeger(L, 2) : 0;
				if (index < 1 || static_cast<size_t>(index) > count + 1)
					FailScript(
						std::format("{} has {} elements, so only 1 to {} can be set", NameOf(part), count, count + 1));
				if (lua_isnil(L, 3))
					FailScript(std::format("an element goes with {}:Remove({})", NameOf(part), index));
				const bool isNew = static_cast<size_t>(index) == count + 1;
				if (isNew)
					place.ValueType->ListResize(place.Value, count + 1);
				try
				{
					WritePart(L, 3, part,
						{place.ValueType->Element, place.ValueType->ListAt(place.Value, static_cast<size_t>(index - 1)),
							place.Limits},
						std::format("{}[{}]", NameOf(part), index));
				}
				catch (const ScriptFailure&)
				{
					if (isNew)
						place.ValueType->ListResize(place.Value, count);
					throw;
				}
				game.Changed(part);
				return 0;
			}
			PushTypeMembers(L, *place.ValueType, part);
			lua_pushvalue(L, 2);
			switch (lua_rawget(L, -2))
			{
			case LUA_TNUMBER:
			{
				const Field& at = place.ValueType->Fields[static_cast<size_t>(lua_tointeger(L, -1))];
				WritePart(L, 3, part, {at.ValueType, static_cast<std::byte*>(place.Value) + at.Offset, &at},
					NameOf(part) + "." + at.Name);
				game.Changed(part);
				return 0;
			}
			case LUA_TLIGHTUSERDATA:
				field = static_cast<const ApiEntry*>(lua_touserdata(L, -1));
				if (!field->Set)
					FailScript(std::format("{}.{} cannot be set", NameOf(part), field->Name));
				return 0;
			case LUA_TNIL:
				break;
			default:
				FailScript(std::format("{} of {} is a function and cannot be set", lua_tostring(L, 2), NameOf(part)));
			}
			std::vector<std::string> known;
			AppendNames(L, lua_gettop(L) - 1, known);
			FailUnknown(L, NameOf(part), std::move(known));
		});
	if (!field)
		return 0;
	lua_settop(L, 3);
	lua_remove(L, 2);
	return field->Set(L);
}

int CountPart(lua_State* L)
{
	return Guard(L,
		[&]
		{
			const LuaPart& part = PartAt(L);
			const ScriptGame::Place place = ScriptState::Of(L).Game().Locate(part);
			if (place.ValueType->Kind != TypeKind::List)
				FailScript(NameOf(part) + " is no list");
			lua_pushinteger(L, static_cast<lua_Integer>(place.ValueType->ListCount(place.Value)));
			return 1;
		});
}

int IsSamePart(lua_State* L)
{
	const LuaPart* a = ObjectAt<LuaPart>(L, 1, ObjectKind::Part);
	const LuaPart* b = ObjectAt<LuaPart>(L, 2, ObjectKind::Part);
	lua_pushboolean(L, a && b && a->At == b->At && a->Component == b->Component && a->StepCount == b->StepCount &&
						   std::equal(a->Steps, a->Steps + a->StepCount, b->Steps));
	return 1;
}

int DescribePart(lua_State* L)
{
	return Guard(L,
		[&]
		{
			const LuaPart& part = PartAt(L);
			const std::string text =
				NameOf(part) + " " + WriteJson(ScriptState::Of(L).Game().ToJson(part), JsonStyle::Compact);
			lua_pushlstring(L, text.data(), text.size());
			return 1;
		});
}

int NextInPart(lua_State* L) // Upvalue: how many were given already.
{
	return Guard(L,
		[&]
		{
			const LuaPart part = PartAt(L);
			const ScriptGame::Place place = ScriptState::Of(L).Game().Locate(part);
			const auto index = static_cast<size_t>(lua_tointeger(L, lua_upvalueindex(1)));
			const bool isList = place.ValueType->Kind == TypeKind::List;
			if (index >= (isList ? place.ValueType->ListCount(place.Value) : place.ValueType->Fields.size()))
			{
				lua_pushnil(L);
				return 1;
			}
			lua_pushinteger(L, static_cast<lua_Integer>(index) + 1);
			lua_replace(L, lua_upvalueindex(1));
			if (isList)
			{
				lua_pushinteger(L, static_cast<lua_Integer>(index) + 1);
				PushPlace(L, part, static_cast<uint32_t>(index), *place.ValueType->Element,
					place.ValueType->ListAt(place.Value, index));
			}
			else
			{
				const Field& field = place.ValueType->Fields[index];
				lua_pushstring(L, field.Name.c_str());
				PushPlace(L, part, static_cast<uint32_t>(index), *field.ValueType,
					static_cast<const std::byte*>(place.Value) + field.Offset);
			}
			return 2;
		});
}

int EachInPart(lua_State* L)
{
	lua_pushinteger(L, 0);
	lua_pushcclosure(L, NextInPart, 1);
	lua_pushvalue(L, 1);
	return 2;
}

int RefuseTable(lua_State* L) // Upvalue: its name.
{
	return Guard(L,
		[&]() -> int
		{
			std::vector<std::string> known;
			AppendNames(L, 1, known);
			FailUnknown(L, lua_tostring(L, lua_upvalueindex(1)), std::move(known));
		});
}

int RefuseChange(lua_State* L)
{
	return luaL_error(L, "%s belongs to the engine and cannot be changed", lua_tostring(L, lua_upvalueindex(1)));
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------------

static void AddFunctions(lua_State* L, const std::vector<luaL_Reg>& functions)
{
	for (const luaL_Reg& each : functions)
	{
		PushFunction(L, each.func);
		lua_setfield(L, -2, each.name);
	}
}

void OpenObject(lua_State* L, const std::string& name)
{
	const int members = lua_gettop(L);
	const auto begin = [&](lua_CFunction index, lua_CFunction set, int upvalues = 2)
	{
		lua_newtable(L);
		for (const auto& [key, function] : {std::pair("__index", index), std::pair("__newindex", set)})
		{
			lua_pushvalue(L, members);
			lua_pushstring(L, name.c_str());
			if (upvalues == 3)
				lua_rawgeti(L, LUA_REGISTRYINDEX, s_ComponentTypesKey);
			lua_pushcclosure(L, function, upvalues);
			lua_setfield(L, -2, key);
		}
		lua_pushcfunction(L, Concatenate);
		lua_setfield(L, -2, "__concat");
		lua_pushstring(L, name.c_str());
		lua_setfield(L, -2, "__name");
		lua_pushstring(L, name.c_str()); // What getmetatable gives a script.
		lua_setfield(L, -2, "__metatable");
	};
	if (name == "Vector")
	{
		begin(IndexVector, SetObject);
		AddFunctions(L, {{"__add", Calculate<Operation::Add>}, {"__sub", Calculate<Operation::Subtract>},
							{"__mul", Calculate<Operation::Multiply>}, {"__div", Calculate<Operation::Divide>},
							{"__unm", Negate}, {"__eq", IsEqualVector}, {"__tostring", DescribeVector}});
		SetObjectTable(L, ObjectKind::Vector);
	}
	else if (name == "Rotation")
	{
		begin(IndexObject, SetObject);
		AddFunctions(L,
			{{"__mul", Calculate<Operation::Multiply>}, {"__eq", IsEqualRotation}, {"__tostring", DescribeRotation}});
		SetObjectTable(L, ObjectKind::Rotation);
	}
	else if (name == "Asset")
	{
		begin(IndexObject, SetObject);
		AddFunctions(L, {{"__tostring", DescribeAsset}});
		SetObjectTable(L, ObjectKind::Asset);
	}
	else if (name == "Timer" || name == "PlayingSound")
	{
		begin(IndexObject, SetObject);
		AddFunctions(L, {{"__tostring", DescribeOther}, {"__eq", IsSameNumber}});
		SetObjectTable(L, name == "Timer" ? ObjectKind::Timer : ObjectKind::Sound);
	}
	else if (name == "Entity")
	{
		lua_newtable(L);
		lua_rawseti(L, LUA_REGISTRYINDEX, s_ComponentTypesKey);
		lua_pushlightuserdata(L, nullptr); // Any: they all share one table.
		begin(IndexEntity, SetObject, 3);
		AddFunctions(L, {{"__tostring", DescribeEntity}});
		lua_setmetatable(L, -2);
		lua_pop(L, 1);
	}
	else if (name == "Component" || name == "List")
	{
		if (lua_rawgeti(L, LUA_REGISTRYINDEX, KeyOf(ObjectKind::Part)) != LUA_TTABLE)
		{
			lua_pop(L, 1);
			lua_newtable(L);
			AddFunctions(
				L, {{"__index", IndexPart}, {"__newindex", SetPart}, {"__len", CountPart}, {"__eq", IsSamePart},
					   {"__pairs", EachInPart}, {"__tostring", DescribePart}, {"__concat", Concatenate}});
			lua_pushliteral(L, "Component");
			lua_setfield(L, -2, "__metatable");
			lua_pushvalue(L, -1);
			SetObjectTable(L, ObjectKind::Part);
			lua_newtable(L);
			lua_rawseti(L, LUA_REGISTRYINDEX, s_ComponentMembersKey);
			lua_newtable(L);
			lua_rawseti(L, LUA_REGISTRYINDEX, s_TypeMembersKey);
		}
		lua_pushvalue(L, members);
		lua_setfield(L, -2, name == "List" ? "ListMembers" : "Members");
	}
	lua_settop(L, members - 1);
}

void AddComponentMembers(lua_State* L, const std::string& name)
{
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_ComponentMembersKey);
	lua_insert(L, -2);
	lua_setfield(L, -2, name.c_str());
	lua_pop(L, 1);
}

void OpenComponentApi(lua_State* L, const ComponentRegistry& components)
{
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_ComponentTypesKey);
	const auto add = [&](const ComponentType* type, const std::string& name)
	{
		lua_pushlightuserdata(L, const_cast<ComponentType*>(type));
		lua_setfield(L, -2, name.c_str());
	};
	const std::vector<const ComponentType*> all = components.All();
	for (const ComponentType* type : all) // First, so that no other one loses its name to them.
		if (const std::string former = ComponentRegistry::FormerNameOf(*type); !former.empty())
			add(type, former);
	for (const ComponentType* type : all)
		add(type, type->Name);
	lua_pop(L, 1);
}

void SealTable(lua_State* L, int globals, const std::string& name)
{
	lua_getfield(L, globals, name.c_str());
	// What scripts get is empty itself, so that also a name that is there cannot be given something else.
	lua_newtable(L);
	lua_newtable(L);
	lua_pushvalue(L, -3);
	lua_newtable(L);
	lua_pushstring(L, name.c_str());
	lua_pushcclosure(L, RefuseTable, 1);
	lua_setfield(L, -2, "__index");
	lua_setmetatable(L, -2);
	lua_setfield(L, -2, "__index");
	lua_pushstring(L, name.c_str());
	lua_pushcclosure(L, RefuseChange, 1);
	lua_setfield(L, -2, "__newindex");
	lua_pushstring(L, name.c_str());
	lua_setfield(L, -2, "__metatable");
	lua_setmetatable(L, -2);
	lua_setfield(L, globals, name.c_str());
	lua_pop(L, 1);
}

void AttachScriptBase(lua_State* L)
{
	const int before = lua_gettop(L);
	if (!lua_istable(L, before)) // All numbers share one metatable, and so do all texts.
		return;
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_ScriptBaseKey);
	const int base = lua_gettop(L);
	lua_pushvalue(L, before);
	// A script may have others behind it (setmetatable(Boss, {__index = Enemy})): then it goes behind the last one.
	for (int depth = 0; depth < 20; depth++)
	{
		if (lua_rawequal(L, -1, base))
			break;
		if (!lua_getmetatable(L, -1))
		{
			lua_newtable(L);
			lua_pushvalue(L, base);
			lua_setfield(L, -2, "__index");
			lua_setmetatable(L, -2);
			break;
		}
		lua_pushliteral(L, "__index");
		if (lua_rawget(L, -2) == LUA_TNIL)
		{
			lua_pushliteral(L, "__index");
			lua_pushvalue(L, base);
			lua_rawset(L, -4); // It may have a __newindex of its own.
			break;
		}
		if (!lua_istable(L, -1))
			break; // Its own function finds whatever it finds.
	}
	lua_settop(L, before);
}

} // namespace Engine
