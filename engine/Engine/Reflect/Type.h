#pragma once
// Descriptions of C++ types, from which everything that has to handle values without knowing them is driven: files, the
// inspector, Lua, the automation interface.
//
// A struct is described once, by a function beside it that is found by its argument:
//
//     struct Light
//     {
//         vec3 Color{1.0f};
//         float Range = 10.0f;
//     };
//     inline void Describe(StructBuilder<Light>& type)
//     {
//         type.Name("Light").Note("Shines in all directions");
//         type.Field("Color", &Light::Color, {.IsColor = true});
//         type.Field("Range", &Light::Range, {.Note = "How far it reaches", .Unit = "m", .Min = 0});
//     }
//
// Types a field can have: bool, whole numbers, float, double, std::string, vec2-4, quat, EntityId, AssetId, Json
// (anything), enums and structs that are described, std::vector of all of these, and Shared<T> of a described struct
// that names no entities and no assets.
#include "Engine/Core/Hash.h"
#include "Engine/Core/Id.h"
#include "Engine/Core/Json.h"
#include "Engine/Core/Shared.h"
#include "Engine/Math/Math.h"

#include <array>
#include <concepts>
#include <cstdint>
#include <functional>
#include <limits>
#include <new>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace Engine
{

struct Type;

enum class TypeKind : uint8_t
{
	Bool,
	Integer,
	Real,
	String,
	Vector, // 2 to 4 floats.
	Rotation,
	Entity, // An EntityId.
	Asset,  // An AssetId.
	Any,    // A Json value.
	Enum,
	List,
	Struct,
	Shared, // Is written as what is in it, and changed only as a whole.
};

struct FieldOptions
{
	std::string_view Note = {}; // One sentence for tooltips and the automation interface.
	std::string_view Unit = {}; // "m", "kg", "degrees".
	double Min = -std::numeric_limits<double>::infinity();
	double Max = std::numeric_limits<double>::infinity();
	bool IsColor = false;            // Of a vector: linear red, green, blue (and opacity).
	bool IsRequired = false;         // It has no default that makes sense: reading a value without it is an error.
	std::string_view AssetKind = {}; // Of an asset: "Mesh". Any other is wrong here.
	// For which values of fields above it this one counts: "Kind: Hinge, Slider; HasLimits: true". They are enums or
	// true and false. Otherwise it keeps what is in it, and the inspector leaves it out.
	std::string_view GoesWith = {};
	// Of a list: its elements only make sense together, as the tiles of a map do. A copy of a prefab in which one is
	// different then has a list of its own.
	bool IsWhole = false;
	// Of a list of structs: the field that tells them apart, a text or an asset. A path can then name one of them,
	// "List[that]", and what is different about a copy of a prefab is found for each by itself.
	std::string_view KeyedBy = {};
	// With KeyedBy: they are kept in the order of their keys, which means nothing, and each of them is one value,
	// whatever it consists of.
	bool IsSet = false;
	// Of an entity: the component that it is about. The editor offers only those that have it.
	std::string_view Having = {};
};
// Where an asset of every kind is right.
inline constexpr std::string_view AnyAssetKind = "Any";

struct FieldCondition
{
	std::string Field;
	std::vector<std::string> Values; // One of them.
};

struct Field
{
	std::string Name;
	const Type* ValueType = nullptr;
	size_t Offset = 0;
	std::string Note;
	std::string Unit;
	double Min = -std::numeric_limits<double>::infinity(); // For each number in it.
	double Max = std::numeric_limits<double>::infinity();
	bool IsColor = false;
	bool IsRequired = false;
	std::string AssetKind;
	std::vector<FieldCondition> GoesWith; // All of them have to be met.
	bool IsWhole = false;
	std::string KeyedBy;
	bool IsSet = false;
	std::string Having;
};

struct EnumValue
{
	std::string Name;
	int64_t Value = 0;
	std::string Note;
};

// Changes data that was written as `From` to what version From + 1 expects.
struct TypeUpgrade
{
	int From = 0;
	std::function<void(Json&)> Run;
};

struct Type
{
	std::string Name;
	std::string FormerName; // What older files and scripts call it. Empty: it has always had this one.
	std::string Note;
	TypeKind Kind = TypeKind::Bool;
	uint64_t Key = 0; // TypeKey<T>()
	size_t Size = 0;
	size_t Alignment = 0;

	void (*Construct)(void* at) = nullptr; // With the default value.
	void (*CopyConstruct)(void* at, const void* from) = nullptr;
	void (*MoveConstruct)(void* at, void* from) = nullptr;
	void (*MoveAssign)(void* to, void* from) = nullptr;
	void (*Destroy)(void* at) = nullptr;

	bool IsSigned = false; // Integer
	int Count = 0;         // Vector
	std::vector<EnumValue> Values;

	const Type* Element = nullptr; // List, Shared
	size_t (*ListCount)(const void* list) = nullptr;
	void* (*ListAt)(void* list, size_t index) = nullptr;
	void (*ListResize)(void* list, size_t count) = nullptr;

	const void* (*LookInto)(const void* shared) = nullptr;  // Shared
	void (*PutInto)(void* shared, void* element) = nullptr; // Moves it.

	std::vector<Field> Fields; // Struct
	bool IsRow = false;        // Written as a list of its values.
	int Version = 1;
	std::vector<TypeUpgrade> Upgrades;
	// What cannot be said of one field alone ("Near has to be less than Far"). May be empty.
	std::function<Result<void>(const void*)> Check;

	const Field* FindField(std::string_view name) const;
};

namespace Detail
{

template <class T>
constexpr uint64_t HashTypeName()
{
#ifdef _MSC_VER
	return HashText(__FUNCSIG__);
#else
	return HashText(__PRETTY_FUNCTION__);
#endif
}

// Of what FieldOptions::GoesWith says.
std::vector<FieldCondition> ReadConditions(std::string_view text);

} // namespace Detail

// The same in every module that was built by the same compiler, unlike the address of a static or typeid.
template <class T>
inline constexpr uint64_t TypeKey = Detail::HashTypeName<T>();

template <class T>
const Type& TypeOf();

template <class T>
class StructBuilder
{
public:
	explicit StructBuilder(Type& type)
		: m_Type(type)
	{
	}

	StructBuilder& Name(std::string_view name)
	{
		m_Type.Name = name;
		return *this;
	}
	// Of a component: it is found by this name as well, and written with the new one.
	StructBuilder& FormerName(std::string_view name)
	{
		m_Type.FormerName = name;
		return *this;
	}
	StructBuilder& Note(std::string_view note)
	{
		m_Type.Note = note;
		return *this;
	}
	// Goes up by one whenever older files need changing to be understood; then an Upgrade is needed as well. Adding a
	// field with a good default needs neither.
	StructBuilder& Version(int version)
	{
		m_Type.Version = version;
		return *this;
	}
	StructBuilder& Upgrade(int from, std::function<void(Json&)> run)
	{
		m_Type.Upgrades.push_back({from, std::move(run)});
		return *this;
	}
	StructBuilder& Check(std::function<Result<void>(const T&)> check)
	{
		m_Type.Check = [check = std::move(check)](const void* value) { return check(*static_cast<const T*>(value)); };
		return *this;
	}
	// For small things that come by the thousands, such as keys of a curve: written as a list of its values in the
	// order of the fields, [0.5, 12], without those at its end that have their default. Reading takes an object as
	// well.
	StructBuilder& Row()
	{
		m_Type.IsRow = true;
		return *this;
	}
	template <class V>
	StructBuilder& Field(std::string_view name, V T::* member, const FieldOptions& options = {})
	{
		const T sample{};
		return Add<V>(name, sample, sample.*member, options);
	}
	// One of the elements of an array, under a name of its own.
	template <class V, size_t N>
	StructBuilder& Field(
		std::string_view name, std::array<V, N> T::* member, size_t index, const FieldOptions& options = {})
	{
		const T sample{};
		return Add<V>(name, sample, (sample.*member)[index], options);
	}

private:
	template <class V>
	StructBuilder& Add(std::string_view name, const T& sample, const V& part, const FieldOptions& options)
	{
		const size_t offset = reinterpret_cast<const char*>(&part) - reinterpret_cast<const char*>(&sample);
		m_Type.Fields.push_back({std::string(name), &TypeOf<V>(), offset, std::string(options.Note),
			std::string(options.Unit), options.Min, options.Max, options.IsColor, options.IsRequired,
			std::string(options.AssetKind), Detail::ReadConditions(options.GoesWith), options.IsWhole,
			std::string(options.KeyedBy), options.IsSet, std::string(options.Having)});
		return *this;
	}

	Type& m_Type;
};

template <class T>
class EnumBuilder
{
public:
	explicit EnumBuilder(Type& type)
		: m_Type(type)
	{
	}
	EnumBuilder& Name(std::string_view name)
	{
		m_Type.Name = name;
		return *this;
	}
	EnumBuilder& Value(std::string_view name, T value, std::string_view note = {})
	{
		m_Type.Values.push_back({std::string(name), static_cast<int64_t>(value), std::string(note)});
		return *this;
	}

private:
	Type& m_Type;
};

namespace Detail
{

template <class T>
struct IsList : std::false_type
{
};
template <class T>
struct IsList<std::vector<T>> : std::true_type
{
};
template <class T>
struct IsShared : std::false_type
{
};
template <class T>
struct IsShared<Shared<T>> : std::true_type
{
	using Element = T;
};

template <class T>
Type MakeType()
{
	Type type;
	type.Key = TypeKey<T>;
	type.Size = sizeof(T);
	type.Alignment = alignof(T);
	type.Construct = [](void* at) { new (at) T{}; };
	type.CopyConstruct = [](void* at, const void* from) { new (at) T(*static_cast<const T*>(from)); };
	type.MoveConstruct = [](void* at, void* from) { new (at) T(std::move(*static_cast<T*>(from))); };
	type.MoveAssign = [](void* to, void* from) { *static_cast<T*>(to) = std::move(*static_cast<T*>(from)); };
	type.Destroy = [](void* at) { static_cast<T*>(at)->~T(); };

	const auto vector = [&](const char* name, int count)
	{
		type.Kind = TypeKind::Vector;
		type.Name = name;
		type.Count = count;
	};
	if constexpr (std::same_as<T, bool>)
	{
		type.Kind = TypeKind::Bool;
		type.Name = "bool";
	}
	else if constexpr (std::integral<T>)
	{
		type.Kind = TypeKind::Integer;
		type.IsSigned = std::signed_integral<T>;
		type.Name = "integer";
	}
	else if constexpr (std::floating_point<T>)
	{
		type.Kind = TypeKind::Real;
		type.Name = "number";
	}
	else if constexpr (std::same_as<T, std::string>)
	{
		type.Kind = TypeKind::String;
		type.Name = "string";
	}
	else if constexpr (std::same_as<T, vec2>)
		vector("vec2", 2);
	else if constexpr (std::same_as<T, vec3>)
		vector("vec3", 3);
	else if constexpr (std::same_as<T, vec4>)
		vector("vec4", 4);
	else if constexpr (std::same_as<T, quat>)
	{
		type.Kind = TypeKind::Rotation;
		type.Name = "rotation";
		type.Construct = [](void* at) { new (at) quat(1.0f, 0.0f, 0.0f, 0.0f); };
	}
	else if constexpr (std::same_as<T, EntityId>)
	{
		type.Kind = TypeKind::Entity;
		type.Name = "entity";
	}
	else if constexpr (std::same_as<T, AssetId>)
	{
		type.Kind = TypeKind::Asset;
		type.Name = "asset";
	}
	else if constexpr (std::same_as<T, Json>)
	{
		type.Kind = TypeKind::Any;
		type.Name = "any";
	}
	else if constexpr (std::is_enum_v<T>)
	{
		type.Kind = TypeKind::Enum;
		type.IsSigned = std::is_signed_v<std::underlying_type_t<T>>;
		EnumBuilder<T> builder(type);
		Describe(builder);
	}
	else if constexpr (IsList<T>::value)
	{
		using E = typename T::value_type;
		static_assert(!std::same_as<E, bool>, "std::vector<bool> has no elements to point at: use uint8_t");
		type.Kind = TypeKind::List;
		type.Element = &TypeOf<E>();
		type.Name = "list of " + type.Element->Name;
		type.ListCount = [](const void* list) { return static_cast<const T*>(list)->size(); };
		type.ListAt = [](void* list, size_t index) -> void* { return &(*static_cast<T*>(list))[index]; };
		type.ListResize = [](void* list, size_t count) { static_cast<T*>(list)->resize(count); };
	}
	else if constexpr (IsShared<T>::value)
	{
		using E = typename IsShared<T>::Element;
		type.Kind = TypeKind::Shared;
		type.Element = &TypeOf<E>();
		type.Name = type.Element->Name;
		type.LookInto = [](const void* shared) -> const void* { return &**static_cast<const T*>(shared); };
		type.PutInto = [](void* shared, void* element)
		{ *static_cast<T*>(shared) = T(std::move(*static_cast<E*>(element))); };
	}
	else
	{
		type.Kind = TypeKind::Struct;
		StructBuilder<T> builder(type);
		Describe(builder);
	}
	return type;
}

} // namespace Detail

template <class T>
const Type& TypeOf()
{
	static const Type s_Type = Detail::MakeType<T>();
	return s_Type;
}

// Letters and digits only, a letter first: names are written in paths ("Keys[2].Time") and in Lua.
bool IsGoodName(std::string_view name);

// Finds what makes no sense in a description, in it and in everything it consists of: names that are missing or used
// twice, versions without a way up from the one before.
Result<void> CheckType(const Type& type);

} // namespace Engine
