#include "Engine/Script/ScriptConvert.h"

#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Core/Text.h"
#include "Engine/Script/ScriptGame.h"
#include "Engine/World/World.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>

namespace Engine
{

void SetObjectTable(lua_State* L, ObjectKind kind)
{
	lua_rawseti(L, LUA_REGISTRYINDEX, KeyOf(kind));
}

void PushVector(lua_State* L, const vec4& value, int count, bool isColor)
{
	LuaVector& vector = NewObject<LuaVector>(L, ObjectKind::Vector);
	vector.Count = static_cast<uint8_t>(count);
	vector.IsColor = isColor;
	for (int i = 0; i < count; i++) // What it does not have is always 0, so that it need not be asked for again.
		vector.Value[i] = value[i];
}

void PushRotation(lua_State* L, const quat& value)
{
	NewObject<LuaRotation>(L, ObjectKind::Rotation).Value = value;
}

void PushAsset(lua_State* L, AssetId asset)
{
	if (!asset)
	{
		lua_pushnil(L);
		return;
	}
	if (lua_rawgeti(L, LUA_REGISTRYINDEX, s_AssetTable) != LUA_TTABLE)
	{
		lua_pop(L, 1);
		lua_newtable(L);
		lua_newtable(L); // What no script holds any more may go.
		lua_pushliteral(L, "v");
		lua_setfield(L, -2, "__mode");
		lua_setmetatable(L, -2);
		lua_pushvalue(L, -1);
		lua_rawseti(L, LUA_REGISTRYINDEX, s_AssetTable);
	}
	if (lua_rawgeti(L, -1, static_cast<lua_Integer>(asset.Value)) != LUA_TUSERDATA)
	{
		lua_pop(L, 1);
		NewObject<LuaAsset>(L, ObjectKind::Asset).Id = asset;
		lua_pushvalue(L, -1);
		lua_rawseti(L, -3, static_cast<lua_Integer>(asset.Value));
	}
	lua_remove(L, -2);
}

// An entity is its handle and nothing else, so it costs nothing, two of the same are equal, and a table that has them
// as its keys is gone through in the same order in every run.
void PushEntity(lua_State* L, Entity entity)
{
	if (entity == Entity::None)
		lua_pushnil(L);
	else
		lua_pushlightuserdata(L, reinterpret_cast<void*>(static_cast<uintptr_t>(entity) + 1));
}

bool IsEntity(lua_State* L, int index)
{
	return lua_type(L, index) == LUA_TLIGHTUSERDATA;
}

Entity EntityAt(lua_State* L, int index)
{
	return IsEntity(L, index) ? static_cast<Entity>(reinterpret_cast<uintptr_t>(lua_touserdata(L, index)) - 1)
							  : Entity::None;
}

Entity LivingEntityAt(lua_State* L, int index)
{
	const Entity entity = EntityAt(L, index);
	if (!ScriptState::Of(L).Game().Content().IsAlive(entity))
		FailScript("the entity is not there any more. entity:IsAlive() tells");
	return entity;
}

std::string DescribeAt(lua_State* L, int index)
{
	switch (lua_type(L, index))
	{
	case LUA_TNONE:
	case LUA_TNIL:
		return "nil";
	case LUA_TBOOLEAN:
		return lua_toboolean(L, index) ? "true" : "false";
	case LUA_TNUMBER:
		return std::format("the number {}", lua_tonumber(L, index));
	case LUA_TSTRING:
		return std::format("the text \"{}\"", std::string_view(lua_tostring(L, index)).substr(0, 200));
	case LUA_TTABLE:
		return "a table";
	case LUA_TFUNCTION:
		return "a function";
	case LUA_TLIGHTUSERDATA:
		return "an Entity";
	case LUA_TUSERDATA:
		break;
	default:
		return "a coroutine";
	}
	const LuaObject* object = static_cast<const LuaObject*>(lua_touserdata(L, index));
	switch (object->Kind)
	{
	case ObjectKind::Vector:
		return std::format("a Vec{}", static_cast<const LuaVector*>(object)->Count);
	case ObjectKind::Rotation:
		return "a Rotation";
	case ObjectKind::Asset:
		return "an Asset";
	case ObjectKind::Part:
		return std::format("{} {}", static_cast<const LuaPart*>(object)->StepCount ? "a part of the" : "a",
			static_cast<const LuaPart*>(object)->Component->Name);
	case ObjectKind::Timer:
		return "a Timer";
	default:
		return "a PlayingSound";
	}
}

// ---------------------------------------------------------------------------------------------------------------------

void PushValue(lua_State* L, const Type& type, const void* value)
{
	luaL_checkstack(L, 8, "too much in one value");
	switch (type.Kind)
	{
	case TypeKind::Bool:
		lua_pushboolean(L, *static_cast<const bool*>(value));
		break;
	case TypeKind::Integer:
	{
		uint64_t bits = 0;
		std::memcpy(&bits, value, type.Size);
		const int unused = 64 - static_cast<int>(type.Size) * 8;
		lua_pushinteger(L, type.IsSigned ? static_cast<int64_t>(bits << unused) >> unused : static_cast<int64_t>(bits));
		break;
	}
	case TypeKind::Real:
		lua_pushnumber(
			L, type.Size == sizeof(float) ? *static_cast<const float*>(value) : *static_cast<const double*>(value));
		break;
	case TypeKind::String:
	{
		const std::string& text = *static_cast<const std::string*>(value);
		lua_pushlstring(L, text.data(), text.size());
		break;
	}
	case TypeKind::Vector:
	{
		vec4 vector(0.0f);
		std::memcpy(&vector, value, type.Size);
		PushVector(L, vector, type.Count);
		break;
	}
	case TypeKind::Rotation:
		PushRotation(L, *static_cast<const quat*>(value));
		break;
	case TypeKind::Entity:
		PushEntity(L, ScriptState::Of(L).Game().Content().Find(*static_cast<const EntityId*>(value)));
		break;
	case TypeKind::Asset:
		PushAsset(L, *static_cast<const AssetId*>(value));
		break;
	case TypeKind::Any:
		PushJson(L, *static_cast<const Json*>(value));
		break;
	case TypeKind::Enum:
	{
		int64_t number = 0;
		std::memcpy(&number, value, type.Size);
		const int unused = 64 - static_cast<int>(type.Size) * 8;
		if (type.IsSigned)
			number = static_cast<int64_t>(static_cast<uint64_t>(number) << unused) >> unused;
		const auto found = std::ranges::find(type.Values, number, &EnumValue::Value);
		lua_pushstring(L, found == type.Values.end() ? "" : found->Name.c_str());
		break;
	}
	case TypeKind::List:
	{
		const size_t count = type.ListCount(value);
		lua_createtable(L, static_cast<int>(count), 0);
		for (size_t i = 0; i < count; i++)
		{
			PushValue(L, *type.Element, type.ListAt(const_cast<void*>(value), i));
			lua_rawseti(L, -2, static_cast<lua_Integer>(i) + 1);
		}
		break;
	}
	case TypeKind::Struct:
		lua_createtable(L, 0, static_cast<int>(type.Fields.size()));
		for (const Field& field : type.Fields)
		{
			PushValue(L, *field.ValueType, static_cast<const std::byte*>(value) + field.Offset);
			lua_setfield(L, -2, field.Name.c_str());
		}
		break;
	case TypeKind::Shared:
		PushValue(L, *type.Element, type.LookInto(value));
		break;
	}
}

[[noreturn]] static void FailValue(lua_State* L, int index, const Type& type, const Field* field, const ValueName& name)
{
	FailScript(std::format("{} has to be {}, not {}", name.Text(), DescribeValid(type, field), DescribeAt(L, index)));
}

void ReadValue(lua_State* L, int index, const Type& type, void* value, const Field* field, const ValueName& name)
{
	const auto isWithin = [&](double number)
	{ return std::isfinite(number) && (!field || (number >= field->Min && number <= field->Max)); };
	switch (type.Kind) // What a game does in every step takes the short way.
	{
	case TypeKind::Bool:
		if (lua_type(L, index) != LUA_TBOOLEAN)
			FailValue(L, index, type, field, name);
		*static_cast<bool*>(value) = lua_toboolean(L, index) != 0;
		return;
	case TypeKind::Real:
	{
		const double number = lua_type(L, index) == LUA_TNUMBER ? lua_tonumber(L, index) : NAN;
		if (!isWithin(number) || (type.Size == sizeof(float) && !std::isfinite(static_cast<float>(number))))
			FailValue(L, index, type, field, name);
		if (type.Size == sizeof(float))
			*static_cast<float*>(value) = static_cast<float>(number);
		else
			*static_cast<double*>(value) = number;
		return;
	}
	case TypeKind::Vector:
		if (const LuaVector* vector = ObjectAt<LuaVector>(L, index, ObjectKind::Vector);
			vector && vector->Count == type.Count)
		{
			for (int i = 0; i < type.Count; i++)
				if (!isWithin(vector->Value[i]))
					FailScript(std::format("{} has to be {}, but its {} is {}", name.Text(), DescribeValid(type, field),
						"xyzw"[i], vector -> Value[i]));
			std::memcpy(value, &vector->Value, type.Size);
			return;
		}
		if (lua_type(L, index) != LUA_TTABLE)
			FailValue(L, index, type, field, name);
		break;
	case TypeKind::Rotation:
		if (const LuaRotation* rotation = ObjectAt<LuaRotation>(L, index, ObjectKind::Rotation))
		{
			*static_cast<quat*>(value) = rotation->Value;
			return;
		}
		break;
	default:
		break;
	}
	const Json json = ToJson(L, index, &type, field, name);
	if (const Result<void> good = FromJson(type, value, json, name.Text(), field); !good)
		FailScript(good.GetError().Message);
}

// ---------------------------------------------------------------------------------------------------------------------

void PushJson(lua_State* L, const Json& value)
{
	luaL_checkstack(L, 8, "too much in one value");
	switch (value.GetKind())
	{
	case Json::Kind::Null:
		lua_pushnil(L);
		break;
	case Json::Kind::Bool:
		lua_pushboolean(L, value.AsBool());
		break;
	case Json::Kind::Integer:
		lua_pushinteger(L, value.AsInteger());
		break;
	case Json::Kind::Real:
		lua_pushnumber(L, value.AsReal());
		break;
	case Json::Kind::String:
		lua_pushlstring(L, value.AsString().data(), value.AsString().size());
		break;
	case Json::Kind::Array:
		lua_createtable(L, static_cast<int>(value.AsArray().size()), 0);
		for (size_t i = 0; i < value.AsArray().size(); i++)
		{
			PushJson(L, value.AsArray()[i]);
			lua_rawseti(L, -2, static_cast<lua_Integer>(i) + 1);
		}
		break;
	case Json::Kind::Object:
		lua_createtable(L, 0, static_cast<int>(value.AsObject().size()));
		for (const Json::Member& member : value.AsObject())
		{
			PushJson(L, member.Value);
			lua_setfield(L, -2, member.Name.c_str());
		}
		break;
	}
}

static Json ObjectToJson(lua_State* L, int index)
{
	const auto* object = static_cast<const LuaObject*>(lua_touserdata(L, index));
	switch (object->Kind)
	{
	case ObjectKind::Vector:
	{
		const auto* vector = static_cast<const LuaVector*>(object);
		Json out = Json::MakeArray();
		for (int i = 0; i < vector->Count; i++)
			out.Append(vector->Value[i]);
		return out;
	}
	case ObjectKind::Rotation:
		return ToJson(static_cast<const LuaRotation*>(object)->Value);
	case ObjectKind::Asset:
		return static_cast<const LuaAsset*>(object)->Id.ToText();
	case ObjectKind::Part:
		return ScriptState::Of(L).Game().ToJson(*static_cast<const LuaPart*>(object));
	default:
		return DescribeAt(L, index);
	}
}

void ExpectText(std::string_view text, const ValueName& name)
{
	constexpr size_t most = size_t(1) << 20;
	if (text.size() > most)
		FailScript(std::format(
			"{} is too large: a text of {} bytes. At most {} can be used here", name.Text(), text.size(), most));
	if (FindInvalidUtf8(text))
		FailScript(name.Text() + " is no text: it is not UTF-8");
}

// A small table that is in itself again and again would become more than the computer has room for.
struct RoomLeft
{
	static constexpr size_t Most = size_t(64) << 20;
	size_t Bytes = Most;

	void Take(size_t bytes, const ValueName& name)
	{
		if (bytes > Bytes)
			FailScript(std::format("{} is too large: written out it has more than {} MB", name.Text(), Most >> 20));
		Bytes -= bytes;
	}
};

static Json Convert(
	lua_State* L, int index, const Type* type, const Field* field, const ValueName& name, RoomLeft& room, int depth)
{
	if (depth > 16 || !lua_checkstack(L, 8))
		FailScript(name.Text() + " goes too deep, or contains itself");
	room.Take(sizeof(Json), name);
	if (type && type->Kind == TypeKind::Shared)
		type = type->Element;
	switch (lua_type(L, index))
	{
	case LUA_TNONE:
	case LUA_TNIL:
		return {};
	case LUA_TBOOLEAN:
		return lua_toboolean(L, index) != 0;
	case LUA_TNUMBER:
	{
		// 3.0 is as good as 3 where a whole number is wanted: Lua makes one of every division.
		if (lua_isinteger(L, index) || (type && type->Kind == TypeKind::Integer))
		{
			int isWhole = 0;
			const lua_Integer number = lua_tointegerx(L, index, &isWhole);
			if (isWhole)
				return static_cast<int64_t>(number);
		}
		const double number = lua_tonumber(L, index);
		if (type && !std::isfinite(number))
			FailScript(std::format("{} has to be {}, not {}", name.Text(), DescribeValid(*type, field), number));
		if (type && type->Kind == TypeKind::Real && type->Size == sizeof(float))
			return static_cast<float>(number);
		return number;
	}
	case LUA_TSTRING:
	{
		size_t length = 0;
		const char* text = lua_tolstring(L, index, &length);
		if (type && type->Kind == TypeKind::Asset)
		{
			const std::string kind = field && field->AssetKind != AnyAssetKind ? field->AssetKind : std::string();
			return FindAsset(ScriptState::Of(L).Assets(), {text, length}, kind).ToText();
		}
		room.Take(length, name);
		ExpectText({text, length}, name);
		return std::string(text, length);
	}
	case LUA_TLIGHTUSERDATA:
		return ScriptState::Of(L).Game().Content().IdOf(LivingEntityAt(L, index)).ToText();
	case LUA_TUSERDATA:
		if (const LuaAsset* asset = ObjectAt<LuaAsset>(L, index, ObjectKind::Asset);
			asset && type && type->Kind == TypeKind::Asset && field && field->AssetKind != AnyAssetKind)
			ExpectKind(ScriptState::Of(L).Assets(), asset->Id, field->AssetKind);
		return ObjectToJson(L, index);
	case LUA_TTABLE:
		break;
	default:
		return DescribeAt(L, index);
	}

	index = lua_absindex(L, index);
	const lua_Integer count = static_cast<lua_Integer>(lua_rawlen(L, index));
	const bool isList = count > 0 || (type && (type->Kind == TypeKind::List || type->Kind == TypeKind::Vector));
	if (isList && !(type && type->Kind == TypeKind::Struct && !type->IsRow))
	{
		Json out = Json::MakeArray();
		for (lua_Integer i = 1; i <= count; i++)
		{
			lua_rawgeti(L, index, i);
			const Type* element = type ? type->Element : nullptr;
			const Field* elementField = field;
			if (type && type->Kind == TypeKind::Struct)
			{
				elementField = static_cast<size_t>(i) <= type->Fields.size() ? &type->Fields[i - 1] : nullptr;
				element = elementField ? elementField->ValueType : nullptr;
			}
			out.Append(Convert(L, -1, element, elementField, name, room, depth + 1));
			lua_pop(L, 1);
		}
		return out;
	}
	Json out = Json::MakeObject();
	std::vector<std::string> keys;
	lua_pushnil(L);
	while (lua_next(L, index))
	{
		if (lua_type(L, -2) == LUA_TSTRING)
		{
			size_t length = 0;
			const char* key = lua_tolstring(L, -2, &length);
			room.Take(length, name);
			ExpectText({key, length}, name);
			keys.emplace_back(key, length);
		}
		else if (type)
			FailScript(std::format("{} has {} as a name in it", name.Text(), DescribeAt(L, -2)));
		else
			keys.emplace_back(); // Told below.
		lua_pop(L, 1);
	}
	std::ranges::sort(keys);
	for (const std::string& key : keys)
	{
		if (key.empty())
			continue;
		lua_pushlstring(L, key.data(), key.size());
		lua_rawget(L, index);
		const Field* part = type && type->Kind == TypeKind::Struct ? type->FindField(key) : nullptr;
		out.AsObject().push_back({key, Convert(L, -1, part ? part->ValueType : nullptr, part, name, room, depth + 1)});
		lua_pop(L, 1);
	}
	return out;
}

Json ToJson(lua_State* L, int index, const Type* type, const Field* field, const ValueName& name)
{
	RoomLeft room;
	return Convert(L, index, type, field, name, room, 0);
}

// ---------------------------------------------------------------------------------------------------------------------

AssetId FindAsset(const AssetDatabase& assets, std::string_view text, std::string_view kind)
{
	const auto isRight = [&](const AssetEntry& entry) { return kind.empty() || entry.Kind == kind; };
	const AssetEntry* found = assets.FindFile(text);
	if (found && isRight(*found))
		return found->Id;
	if (const std::optional<AssetId> id = AssetId::Parse(text))
		if (assets.Find(*id))
			return *id;
	// A part of a file, or the only one of this kind in it.
	std::vector<const AssetEntry*> parts;
	std::vector<std::string> known;
	for (const AssetEntry* entry : assets.All())
	{
		if (!isRight(*entry))
			continue;
		const bool isPart = entry->Whole && !entry->Path.empty();
		if (isPart && entry->Path == text)
			parts.push_back(entry);
		const std::string whole = isPart                ? entry->Path + "/" + entry->Name
								  : entry->Path.empty() ? entry->Name
														: entry->Path;
		if (whole == text)
			return entry->Id;
		known.push_back(whole);
	}
	if (parts.size() == 1)
		return parts.front()->Id;
	if (parts.size() > 1)
	{
		std::vector<std::string> names;
		for (const AssetEntry* part : parts)
			names.push_back(std::format("\"{}/{}\"", text, part->Name));
		FailScript(std::format("{} has several of the kind {}: {}", text, kind, JoinWords(names, "or")));
	}
	if (found)
		ExpectKind(assets, found->Id, kind);
	FailScript(std::format("there is no {} \"{}\" in the project.{} A path begins at the project's folder",
		kind.empty() ? "asset" : std::string(kind), text, Suggest(text, known)));
}

void ExpectKind(const AssetDatabase& assets, AssetId asset, std::string_view kind)
{
	if (const Result<const AssetEntry*> good = assets.Expect(asset, kind); !good)
		FailScript(good.GetError().Message);
}

} // namespace Engine
