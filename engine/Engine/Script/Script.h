#pragma once
// Scripts as assets, and the component that puts them on an entity. docs/LUA.md tells how they are written and when
// they are called.
#include "Engine/Assets/Asset.h"
#include "Engine/Core/Json.h"
#include "Engine/Reflect/Type.h"

#include <string>
#include <string_view>
#include <vector>

namespace Engine
{

class ComponentRegistry;

struct Script // What is in a .lua file. What it says is found out by a ScriptBook.
{
	static constexpr const char* s_AssetKind = "Script";
	std::string Text;
};
void Describe(StructBuilder<Script>& type);
AssetImporter MakeScriptImporter();

// What a new script begins with. `name`: of the file.
std::string MakeScriptStart(std::string_view name);

enum class ScriptValueKind : uint8_t
{
	Number,
	Whole,
	Switch,
	Text,
	Vector2,
	Vector3,
	Vector4,
	Rotation,
	Color,
	Choice,
	Entity,
	Asset,
};
void Describe(EnumBuilder<ScriptValueKind>& type);

// Something a script wants to be given, as its Values say.
struct ScriptValueInfo
{
	std::string Name;
	ScriptValueKind Kind = ScriptValueKind::Number;
	Json Start; // As it would be written in a component. Of an asset its id.
	double Min = -std::numeric_limits<double>::infinity();
	double Max = std::numeric_limits<double>::infinity();
	std::string Unit;
	std::string Note;
	std::vector<std::string> Choices;
	std::string AssetKind; // AnyAssetKind: every one is right.

	bool operator==(const ScriptValueInfo&) const = default;
};

// One that is something else than the script says.
struct ScriptValue
{
	std::string Name;
	Json Value;
	// Those of these kinds have a place of their own, so that everything that follows references finds them.
	EntityId Entity;
	AssetId Asset;

	bool operator==(const ScriptValue&) const = default;
};
void Describe(StructBuilder<ScriptValue>& type);

struct ScriptUse
{
	AssetId Script;
	bool IsOn = true;
	std::vector<ScriptValue> Values;

	const ScriptValue* Find(std::string_view name) const;
	bool operator==(const ScriptUse&) const = default;
};
void Describe(StructBuilder<ScriptUse>& type);

// What an entity does. An entity can have several scripts; they are called in this order.
struct Scripts
{
	std::vector<ScriptUse> List;
};
void Describe(StructBuilder<Scripts>& type);
void AddScriptComponents(ComponentRegistry& components);

// `value` as somebody would write it for this kind: 4, "Easy", [0, 1, 0], an id. Says what would be valid.
Result<ScriptValue> MakeScriptValue(const ScriptValueInfo& info, const Json& value);
// The other way round. Null, for none: what the script says.
Json ReadScriptValue(const ScriptValueInfo& info, const ScriptValue* value);
// "a number from 0 to 20 (m/s)"
std::string DescribeValid(const ScriptValueInfo& info);
// The type a value of this kind has when it is edited, and its limits.
Field MakeField(const ScriptValueInfo& info);

} // namespace Engine
