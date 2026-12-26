#pragma once
// Binds C++ functions to Lua and describes them at the same time: what they take and give back is read off the function
// itself, only names and notes are written beside it.
//
//     api.Table("Input", "What the player does");
//     api.Function("IsDown", {"action"}, "Whether it is held.",
//         [](ScriptCall& call, const std::string& action) { return call.Game().ActionOf(action).IsDown; });
//
// A parameter of the type std::optional may be left out. One of a described struct is a table with its fields. The
// lambdas must not capture anything.
#include "Engine/Script/ScriptApi.h"
#include "Engine/Script/ScriptConvert.h"
#include "Engine/Script/ScriptGame.h"

#include <cassert>
#include <cmath>
#include <optional>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace Engine
{

class ScriptCall // The first parameter of a function that needs it.
{
public:
	explicit ScriptCall(lua_State* L)
		: L(L)
	{
	}
	lua_State* const L;
	ScriptState& State() const { return ScriptState::Of(L); }
	ScriptGame& Game() const { return State().Game(); }
};

// Parameters whose type only the function itself knows.
struct LuaAnything
{
	int Index = 0;
};
struct LuaFunction
{
	int Index = 0;
};
struct LuaTable
{
	int Index = 0;
};
struct LivingEntity // One that is there.
{
	Entity At = Entity::None;
};
template <class T>
struct PartOf // A component of this type.
{
	T* Is = nullptr;
	T* operator->() const { return Is; }
};
template <AssetType T>
struct AssetOf // Of this kind.
{
	AssetId Id;
};
struct Results // What the function has put on the stack itself.
{
	int Count = 0;
};

namespace Detail
{

template <class T>
concept Described = std::is_class_v<T> && requires(StructBuilder<T>& builder) { Describe(builder); };

// Name; Is(L, index); Get(L, index, name); Push(L, value)
template <class T>
struct LuaType;

template <>
struct LuaType<bool>
{
	static std::string Name() { return "boolean"; }
	static bool Is(lua_State* L, int i) { return lua_isboolean(L, i); }
	static bool Get(lua_State* L, int i, const ValueName&) { return lua_toboolean(L, i) != 0; }
	static void Push(lua_State* L, bool value) { lua_pushboolean(L, value); }
};
template <std::integral T>
	requires(!std::same_as<T, bool>)
struct LuaType<T>
{
	static std::string Name() { return "integer"; }
	static bool Is(lua_State* L, int i)
	{
		int isWhole = 0;
		const lua_Integer value = lua_type(L, i) == LUA_TNUMBER ? lua_tointegerx(L, i, &isWhole) : 0;
		return isWhole && std::in_range<T>(value);
	}
	static T Get(lua_State* L, int i, const ValueName&) { return static_cast<T>(lua_tointeger(L, i)); }
	static void Push(lua_State* L, T value) { lua_pushinteger(L, static_cast<lua_Integer>(value)); }
};
template <std::floating_point T>
struct LuaType<T>
{
	static std::string Name() { return "number"; }
	static bool Is(lua_State* L, int i)
	{
		return lua_type(L, i) == LUA_TNUMBER && std::isfinite(static_cast<T>(lua_tonumber(L, i)));
	}
	static T Get(lua_State* L, int i, const ValueName&) { return static_cast<T>(lua_tonumber(L, i)); }
	static void Push(lua_State* L, T value) { lua_pushnumber(L, value); }
};
template <>
struct LuaType<std::string>
{
	static std::string Name() { return "string"; }
	static bool Is(lua_State* L, int i) { return lua_type(L, i) == LUA_TSTRING; }
	static std::string Get(lua_State* L, int i, const ValueName& name)
	{
		size_t length = 0;
		const char* text = lua_tolstring(L, i, &length);
		ExpectText({text, length}, name);
		return {text, length};
	}
	static void Push(lua_State* L, const std::string& value) { lua_pushlstring(L, value.data(), value.size()); }
};
template <int N>
struct LuaVectorType
{
	using T = glm::vec<N, float>;
	static std::string Name() { return "Vec" + std::to_string(N); }
	static bool Is(lua_State* L, int i)
	{
		const LuaVector* vector = ObjectAt<LuaVector>(L, i, ObjectKind::Vector);
		return vector && vector->Count == N;
	}
	static T Get(lua_State* L, int i, const ValueName&)
	{
		return T(ObjectAt<LuaVector>(L, i, ObjectKind::Vector)->Value);
	}
	static void Push(lua_State* L, const T& value)
	{
		vec4 whole(0.0f);
		for (int i = 0; i < N; i++)
			whole[i] = value[i];
		PushVector(L, whole, N);
	}
};
template <>
struct LuaType<vec2> : LuaVectorType<2>
{
};
template <>
struct LuaType<vec3> : LuaVectorType<3>
{
};
template <>
struct LuaType<vec4> : LuaVectorType<4>
{
};
template <>
struct LuaType<quat>
{
	static std::string Name() { return "Rotation"; }
	static bool Is(lua_State* L, int i) { return ObjectAt<LuaRotation>(L, i, ObjectKind::Rotation) != nullptr; }
	static quat Get(lua_State* L, int i, const ValueName&)
	{
		return ObjectAt<LuaRotation>(L, i, ObjectKind::Rotation)->Value;
	}
	static void Push(lua_State* L, const quat& value) { PushRotation(L, value); }
};
template <>
struct LuaType<Entity>
{
	static std::string Name() { return "Entity"; }
	static bool Is(lua_State* L, int i) { return IsEntity(L, i); }
	static Entity Get(lua_State* L, int i, const ValueName&) { return EntityAt(L, i); }
	static void Push(lua_State* L, Entity value) { PushEntity(L, value); }
};
template <>
struct LuaType<LivingEntity>
{
	static std::string Name() { return "Entity"; }
	static bool Is(lua_State* L, int i) { return IsEntity(L, i); }
	static LivingEntity Get(lua_State* L, int i, const ValueName&) { return {LivingEntityAt(L, i)}; }
};
template <>
struct LuaType<AssetId> // Also by its path.
{
	static std::string Name() { return "Asset"; }
	static bool Is(lua_State* L, int i)
	{
		return lua_type(L, i) == LUA_TSTRING || ObjectAt<LuaAsset>(L, i, ObjectKind::Asset);
	}
	static AssetId Get(lua_State* L, int i, const ValueName&)
	{
		if (const LuaAsset* asset = ObjectAt<LuaAsset>(L, i, ObjectKind::Asset))
			return asset->Id;
		return FindAsset(ScriptState::Of(L).Assets(), lua_tostring(L, i), {});
	}
	static void Push(lua_State* L, AssetId value) { PushAsset(L, value); }
};
template <class T>
struct LuaType<AssetOf<T>>
{
	static std::string Name() { return T::s_AssetKind; }
	static bool Is(lua_State* L, int i) { return LuaType<AssetId>::Is(L, i); }
	static AssetOf<T> Get(lua_State* L, int i, const ValueName&)
	{
		if (const LuaAsset* asset = ObjectAt<LuaAsset>(L, i, ObjectKind::Asset))
		{
			ExpectKind(ScriptState::Of(L).Assets(), asset->Id, T::s_AssetKind);
			return {asset->Id};
		}
		return {FindAsset(ScriptState::Of(L).Assets(), lua_tostring(L, i), T::s_AssetKind)};
	}
};
template <>
struct LuaType<LuaVector*>
{
	static std::string Name() { return "Vector"; }
	static bool Is(lua_State* L, int i) { return ObjectAt<LuaVector>(L, i, ObjectKind::Vector) != nullptr; }
	static LuaVector* Get(lua_State* L, int i, const ValueName&)
	{
		return ObjectAt<LuaVector>(L, i, ObjectKind::Vector);
	}
};
template <>
struct LuaType<LuaVector>
{
	static std::string Name() { return "Vector"; }
	static void Push(lua_State* L, const LuaVector& value) { PushVector(L, value.Value, value.Count, value.IsColor); }
};
template <>
struct LuaType<LuaPart*>
{
	static std::string Name() { return "component"; }
	static bool Is(lua_State* L, int i) { return ObjectAt<LuaPart>(L, i, ObjectKind::Part) != nullptr; }
	static LuaPart* Get(lua_State* L, int i, const ValueName&) { return ObjectAt<LuaPart>(L, i, ObjectKind::Part); }
};
template <class T>
struct LuaType<PartOf<T>>
{
	static std::string Name() { return TypeOf<T>().Name; }
	static bool Is(lua_State* L, int i)
	{
		const LuaPart* part = ObjectAt<LuaPart>(L, i, ObjectKind::Part);
		return part && part->StepCount == 0 && part->Component->Description.Key == TypeKey<T>;
	}
	static PartOf<T> Get(lua_State* L, int i, const ValueName&)
	{
		return {static_cast<T*>(ScriptState::Of(L).Game().Locate(*ObjectAt<LuaPart>(L, i, ObjectKind::Part)).Value)};
	}
};
template <>
struct LuaType<LuaTimer>
{
	static std::string Name() { return "Timer"; }
	static bool Is(lua_State* L, int i) { return ObjectAt<LuaTimer>(L, i, ObjectKind::Timer) != nullptr; }
	static LuaTimer Get(lua_State* L, int i, const ValueName&) { return *ObjectAt<LuaTimer>(L, i, ObjectKind::Timer); }
	static void Push(lua_State* L, const LuaTimer& value)
	{
		NewObject<LuaTimer>(L, ObjectKind::Timer).Number = value.Number;
	}
};
template <>
struct LuaType<LuaSound>
{
	static std::string Name() { return "PlayingSound"; }
	static bool Is(lua_State* L, int i) { return ObjectAt<LuaSound>(L, i, ObjectKind::Sound) != nullptr; }
	static LuaSound Get(lua_State* L, int i, const ValueName&) { return *ObjectAt<LuaSound>(L, i, ObjectKind::Sound); }
	static void Push(lua_State* L, const LuaSound& value)
	{
		NewObject<LuaSound>(L, ObjectKind::Sound).Number = value.Number;
	}
};
template <>
struct LuaType<LuaAnything>
{
	static std::string Name() { return "any"; }
	static bool Is(lua_State*, int) { return true; }
	static LuaAnything Get(lua_State*, int i, const ValueName&) { return {i}; }
};
template <>
struct LuaType<LuaFunction>
{
	static std::string Name() { return "function"; }
	static bool Is(lua_State* L, int i) { return lua_type(L, i) == LUA_TFUNCTION; }
	static LuaFunction Get(lua_State*, int i, const ValueName&) { return {i}; }
};
template <>
struct LuaType<LuaTable>
{
	static std::string Name() { return "table"; }
	static bool Is(lua_State* L, int i) { return lua_type(L, i) == LUA_TTABLE; }
	static LuaTable Get(lua_State*, int i, const ValueName&) { return {i}; }
};
template <class T>
struct LuaType<std::vector<T>>
{
	static std::string Name() { return "list of " + LuaType<T>::Name(); }
	static void Push(lua_State* L, const std::vector<T>& values)
	{
		lua_createtable(L, static_cast<int>(values.size()), 0);
		for (size_t i = 0; i < values.size(); i++)
		{
			LuaType<T>::Push(L, values[i]);
			lua_rawseti(L, -2, static_cast<lua_Integer>(i) + 1);
		}
	}
};
template <Described T>
struct LuaType<T>
{
	static std::string Name() { return TypeOf<T>().Name; }
	static bool Is(lua_State* L, int i) { return lua_type(L, i) == LUA_TTABLE; }
	static T Get(lua_State* L, int i, const ValueName& name)
	{
		T value{};
		ReadValue(L, i, TypeOf<T>(), &value, nullptr, name);
		return value;
	}
	static void Push(lua_State* L, const T& value) { PushValue(L, TypeOf<T>(), &value); }
};

// The fields of a table, if T is one or a list of them.
template <class T>
struct FieldsOf
{
	static const Type* Get()
	{
		if constexpr (Described<T>)
			return &TypeOf<T>();
		else
			return nullptr;
	}
};
template <class T>
struct FieldsOf<std::vector<T>> : FieldsOf<T>
{
};
template <class T>
struct FieldsOf<std::optional<T>> : FieldsOf<T>
{
};

template <class T>
struct Optional : std::false_type
{
	using Type = T;
};
template <class T>
struct Optional<std::optional<T>> : std::true_type
{
	using Type = T;
};

template <class F>
struct Bound // What is known of a bound function, once in the program.
{
	static inline const ApiEntry* s_Entry = nullptr;
	static inline uint64_t s_Calls = 0;
};

std::string DescribeWrongArgument(lua_State* L, const ApiEntry& entry, size_t index, int stackIndex);
int RaiseFailure(lua_State* L, const ApiEntry& entry, const ScriptFailure& failure);

template <class T>
T ReadArgument(lua_State* L, const ApiEntry& entry, size_t index, bool isMethod)
{
	using Plain = typename Optional<T>::Type;
	const int at = static_cast<int>(index) + 1;
	if constexpr (Optional<T>::value)
		if (lua_isnoneornil(L, at))
			return std::nullopt;
	if (!LuaType<Plain>::Is(L, at))
		FailScript(DescribeWrongArgument(L, entry, index, at));
	const size_t parameter = index - (isMethod ? 1 : 0);
	const bool isSelf = isMethod && index == 0;
	return LuaType<Plain>::Get(L, at, {isSelf ? std::string_view("self") : entry.Parameters[parameter].Name});
}

template <class F, class Signature>
struct Caller;
template <class F, class R, class... A>
struct Caller<F, R (F::*)(A...) const>
{
	static constexpr bool TakesCall = []
	{
		if constexpr (sizeof...(A) > 0)
			return std::same_as<std::tuple_element_t<0, std::tuple<std::remove_reference_t<A>...>>, ScriptCall>;
		return false;
	}();
	static constexpr size_t Count = sizeof...(A) - (TakesCall ? 1 : 0);
	template <size_t I>
	using Argument =
		std::remove_cvref_t<std::tuple_element_t<I + (TakesCall ? 1 : 0), std::tuple<std::remove_reference_t<A>...>>>;
	using Result = std::remove_cvref_t<R>;

	static std::string NameOfResult()
	{
		if constexpr (std::is_void_v<R> || std::same_as<Result, Results>)
			return {};
		else if constexpr (Optional<Result>::value)
			return LuaType<typename Optional<Result>::Type>::Name() + "?";
		else
			return LuaType<Result>::Name();
	}
	static void DescribeParameters(ApiEntry& entry, const std::vector<std::string>& names, bool isMethod)
	{
		[&]<size_t... I>(std::index_sequence<I...>)
		{
			const auto add = [&]<size_t N>(std::integral_constant<size_t, N>)
			{
				using T = Argument<N>;
				if (!(isMethod && N == 0))
					entry.Parameters.push_back({names.at(N - (isMethod ? 1 : 0)),
						LuaType<typename Optional<T>::Type>::Name(), Optional<T>::value, FieldsOf<T>::Get()});
			};
			(add(std::integral_constant<size_t, I>()), ...);
		}(std::make_index_sequence<Count>());
		assert(entry.Parameters.size() == names.size());
	}
	static int Call(lua_State* L, const ApiEntry& entry)
	{
		const ScriptState::Calling calling(L);
		const bool isMethod = entry.Kind == ApiKind::Method || entry.Kind == ApiKind::Field;
		return [&]<size_t... I>(std::index_sequence<I...>)
		{
			// In braces, so that they are read from the first to the last.
			std::tuple<Argument<I>...> arguments{ReadArgument<Argument<I>>(L, entry, I, isMethod)...};
			const auto run = [&]
			{
				if constexpr (TakesCall)
				{
					ScriptCall call(L);
					return F{}(call, std::get<I>(arguments)...);
				}
				else
					return F{}(std::get<I>(arguments)...);
			};
			if constexpr (std::is_void_v<R>)
			{
				run();
				return 0;
			}
			else if constexpr (std::same_as<Result, Results>)
				return run().Count;
			else
			{
				const Result result = run();
				if constexpr (Optional<Result>::value)
				{
					if (result)
						LuaType<typename Optional<Result>::Type>::Push(L, *result);
					else
						lua_pushnil(L);
				}
				else
					LuaType<Result>::Push(L, result);
				return 1;
			}
		}(std::make_index_sequence<Count>());
	}
};
template <class F>
using CallerOf = Caller<F, decltype(&F::operator())>;

template <class F>
int Trampoline(lua_State* L)
{
	Bound<F>::s_Calls++;
	const ApiEntry& entry = *Bound<F>::s_Entry;
	LuaHooks::Count(L, 50);               // About as much work as so many steps of Lua, and often more.
	std::optional<ScriptFailure> failure; // Outside of the catch: Lua's own error must not leave from inside of one.
	try
	{
		return CallerOf<F>::Call(L, entry);
	}
	catch (ScriptFailure& thrown)
	{
		failure = std::move(thrown);
	}
	return RaiseFailure(L, entry, *failure);
}

} // namespace Detail

class ApiBuilder
{
public:
	explicit ApiBuilder(ScriptApi& api)
		: m_Api(api)
	{
	}

	// What follows belongs to it.
	void Table(const std::string& name, const std::string& note) { Begin(name, ApiOwner::Kind::Table, note); }
	void Object(const std::string& name, const std::string& note) { Begin(name, ApiOwner::Kind::Object, note); }
	void Component(const std::string& name) { Begin(name, ApiOwner::Kind::Component, {}); }
	void Script(const std::string& name, const std::string& note) { Begin(name, ApiOwner::Kind::Script, note); }
	void Open(const std::string& name, const std::string& note) { Begin(name, ApiOwner::Kind::Open, note); }
	// Names of their own. Can be said again, without a note, for some more.
	void Globals(const std::string& note = {}) { Begin({}, ApiOwner::Kind::Table, note); }

	// Of an object, a component or a script it is a method, and its first parameter is what it is called on.
	template <class F>
	ApiEntry& Function(const std::string& name, const std::vector<std::string>& parameters, const std::string& note, F)
	{
		static_assert(std::is_empty_v<F>, "a bound function must not capture anything");
		const bool isMethod = m_Api.Owners.back().Is != ApiOwner::Kind::Table;
		ApiEntry& entry = Add(isMethod ? ApiKind::Method : ApiKind::Function, name, note);
		Detail::CallerOf<F>::DescribeParameters(entry, parameters, isMethod);
		entry.Returns = Detail::CallerOf<F>::NameOfResult();
		entry.ReturnedFields = Detail::FieldsOf<typename Detail::CallerOf<F>::Result>::Get();
		entry.Call = Detail::Trampoline<F>;
		entry.Calls = &Detail::Bound<F>::s_Calls;
		Detail::Bound<F>::s_Entry = &entry;
		return entry;
	}
	// Something in a table that makes one, such as Rotation.Around.
	template <class F>
	ApiEntry& Static(
		const std::string& name, const std::vector<std::string>& parameters, const std::string& note, F run)
	{
		const ApiOwner::Kind before = std::exchange(m_Api.Owners.back().Is, ApiOwner::Kind::Table);
		ApiEntry& entry = Function(name, parameters, note, run);
		m_Api.Owners.back().Is = before;
		return entry;
	}
	template <class Get>
	ApiEntry& Field(const std::string& name, const std::string& note, Get)
	{
		static_assert(std::is_empty_v<Get>);
		ApiEntry& entry = Add(ApiKind::Field, name, note);
		entry.Returns = Detail::CallerOf<Get>::NameOfResult();
		entry.Call = Detail::Trampoline<Get>;
		entry.Calls = &Detail::Bound<Get>::s_Calls;
		Detail::Bound<Get>::s_Entry = &entry;
		return entry;
	}
	template <class Get, class Set>
	ApiEntry& Field(const std::string& name, const std::string& note, Get get, Set)
	{
		ApiEntry& entry = Field(name, note, get);
		entry.CanSet = true;
		entry.Set = Detail::Trampoline<Set>;
		entry.SetCalls = &Detail::Bound<Set>::s_Calls;
		entry.Parameters.push_back({"value", entry.Returns});
		Detail::Bound<Set>::s_Entry = &entry;
		return entry;
	}
	void Constant(const std::string& name, const std::string& type, const std::string& note)
	{
		Add(ApiKind::Field, name, note).Returns = type;
	}
	void Callback(ScriptCallback callback, const std::vector<ApiParameter>& parameters, const std::string& note)
	{
		ApiEntry& entry = Add(ApiKind::Callback, NameOf(callback), note);
		entry.Parameters = parameters;
		entry.Calls = &CallsOf(callback);
	}

private:
	void Begin(const std::string& name, ApiOwner::Kind kind, const std::string& note)
	{
		m_Api.Owners.push_back({name, kind, note});
	}
	ApiEntry& Add(ApiKind kind, const std::string& name, const std::string& note)
	{
		assert(!m_Api.Find(m_Api.Owners.back().Name, name) && "this name is there already");
		ApiEntry entry;
		entry.Kind = kind;
		entry.Owner = m_Api.Owners.back().Name;
		entry.Name = name;
		entry.Note = note;
		return m_Api.Entries.emplace_back(std::move(entry));
	}

	ScriptApi& m_Api;
};

// Each binds its part.
void AddMathApi(ApiBuilder& api);
void AddWorldApi(ApiBuilder& api);
void AddComponentApi(ApiBuilder& api);
void AddGameApi(ApiBuilder& api);
void AddPhysicsApi(ApiBuilder& api);
void AddSoundApi(ApiBuilder& api);
void AddInterfaceApi(ApiBuilder& api);
void AddScriptApi(ApiBuilder& api);

} // namespace Engine
