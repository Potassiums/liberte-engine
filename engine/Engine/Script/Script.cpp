#include "Engine/Script/Script.h"

#include "Engine/Core/File.h"
#include "Engine/Core/Text.h"
#include "Engine/Reflect/Value.h"
#include "Engine/World/ComponentRegistry.h"

#include <algorithm>
#include <cassert>
#include <format>

namespace Engine
{

void Describe(StructBuilder<Script>& type)
{
	type.Name("Script");
	type.Field("Text", &Script::Text, {.Note = "Lua 5.4"});
}

namespace
{

Result<std::string> ReadScriptFile(const std::filesystem::path& path)
{
	Result<std::string> text = ReadTextFile(path);
	if (!text)
		return text;
	if (const std::optional<size_t> wrong = FindInvalidUtf8(*text))
	{
		const std::string_view before = std::string_view(*text).substr(0, *wrong);
		return Error{"is not UTF-8. A text editor can save it as that", PathToUtf8(path),
			static_cast<int>(std::ranges::count(before, '\n')) + 1};
	}
	return text;
}

class ScriptFile : public AssetFile
{
public:
	explicit ScriptFile(std::filesystem::path path)
		: m_Path(std::move(path))
	{
	}
	Result<std::shared_ptr<const void>> Read(const AssetPart*) override
	{
		Result<std::string> text = ReadScriptFile(m_Path);
		if (!text)
			return text.GetError();
		return std::shared_ptr<const void>(std::make_shared<Script>(text.Take()));
	}

private:
	std::filesystem::path m_Path;
};

} // namespace

AssetImporter MakeScriptImporter()
{
	return {.Kind = Script::s_AssetKind,
		.Extensions = {".lua"},
		.Open = [](const AssetSource& source) -> Result<std::unique_ptr<AssetFile>>
		{ return std::unique_ptr<AssetFile>(std::make_unique<ScriptFile>(source.Path)); },
		.Content = &TypeOf<Script>(),
		.ReadContent = [](const std::filesystem::path& path, void* content) -> Result<void>
		{
			Result<std::string> text = ReadScriptFile(path);
			if (!text)
				return text.GetError();
			static_cast<Script*>(content)->Text = text.Take();
			return {};
		},
		.WriteContent = [](const std::filesystem::path& path, const void* content)
		{ return WriteTextFile(path, static_cast<const Script*>(content)->Text); },
		.StartContent = [](std::string_view name, void* content)
		{ static_cast<Script*>(content)->Text = MakeScriptStart(name); }};
}

std::string MakeScriptStart(std::string_view name)
{
	std::string word; // The file may be called anything, but a name in Lua may not.
	for (const char c : name)
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || (c >= '0' && c <= '9' && !word.empty()))
			word += word.empty() && c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
	if (word.empty())
		word = "Thing";
	// The first line tells text editors with the Lua language server what self is (.lua-api/engine.lua).
	return std::format(R"(---@class {0}: Script
local {0} = {{}}

-- What can be set for each entity in Details.
{0}.Values = {{
	{{"Speed", 90, Unit = "degrees/s", Note = "How fast it turns"}},
}}

-- Once, when the game begins or the entity is made.
function {0}:Create()
end

-- In every step of the game. seconds: how long the step is.
function {0}:Update(seconds)
	local transform = self.Entity.Transform
	transform.Rotation = Rotation.Around(Vec3(0, 1, 0), self.Speed * seconds) * transform.Rotation
end

return {0}
)",
		word);
}

// ---------------------------------------------------------------------------------------------------------------------

void Describe(EnumBuilder<ScriptValueKind>& type)
{
	using enum ScriptValueKind;
	type.Name("ScriptValueKind").Value("Number", Number).Value("Whole", Whole, "A whole number");
	type.Value("Switch", Switch, "True or false").Value("Text", Text);
	type.Value("Vector2", Vector2).Value("Vector3", Vector3).Value("Vector4", Vector4);
	type.Value("Rotation", Rotation)
		.Value("Color", Color, "Linear red, green, blue, and opacity if it has four numbers");
	type.Value("Choice", Choice, "One of a few texts");
	type.Value("Entity", Entity).Value("Asset", Asset);
}

void Describe(StructBuilder<ScriptValue>& type)
{
	type.Name("ScriptValue").Note("Script.SetValues writes them");
	type.Field("Name", &ScriptValue::Name, {.Note = "Of one of the script's Values", .IsRequired = true});
	type.Field("Value", &ScriptValue::Value, {.Note = "Null, if it is an entity or an asset"});
	type.Field("Entity", &ScriptValue::Entity);
	type.Field("Asset", &ScriptValue::Asset, {.AssetKind = AnyAssetKind});
}

void Describe(StructBuilder<ScriptUse>& type)
{
	type.Name("ScriptUse");
	type.Field("Script", &ScriptUse::Script, {.AssetKind = Script::s_AssetKind});
	type.Field("IsOn", &ScriptUse::IsOn, {.Note = "False: as if it were not there"});
	type.Field("Values", &ScriptUse::Values,
		{.Note = "Those that are something else than the script says", .KeyedBy = "Name", .IsSet = true});
}

void Describe(StructBuilder<Scripts>& type)
{
	type.Name("Scripts").Note("What the entity does while the game is played");
	type.Field("List", &Scripts::List, {.Note = "They are called in this order", .KeyedBy = "Script"});
}

void AddScriptComponents(ComponentRegistry& components)
{
	[[maybe_unused]] const bool isAdded = components.Add<Scripts>().IsOk();
	assert(isAdded);
}

const ScriptValue* ScriptUse::Find(std::string_view name) const
{
	const auto found = std::ranges::find(Values, name, &ScriptValue::Name);
	return found == Values.end() ? nullptr : &*found;
}

// ---------------------------------------------------------------------------------------------------------------------

Field MakeField(const ScriptValueInfo& info)
{
	Field field;
	field.Name = info.Name;
	field.Note = info.Note;
	field.Unit = info.Unit;
	field.Min = info.Min;
	field.Max = info.Max;
	field.AssetKind = info.AssetKind;
	switch (info.Kind)
	{
	case ScriptValueKind::Number:
		field.ValueType = &TypeOf<double>();
		break;
	case ScriptValueKind::Whole:
		field.ValueType = &TypeOf<int64_t>();
		break;
	case ScriptValueKind::Switch:
		field.ValueType = &TypeOf<bool>();
		break;
	case ScriptValueKind::Text:
	case ScriptValueKind::Choice:
		field.ValueType = &TypeOf<std::string>();
		break;
	case ScriptValueKind::Vector2:
		field.ValueType = &TypeOf<vec2>();
		break;
	case ScriptValueKind::Vector3:
		field.ValueType = &TypeOf<vec3>();
		break;
	case ScriptValueKind::Vector4:
		field.ValueType = &TypeOf<vec4>();
		break;
	case ScriptValueKind::Rotation:
		field.ValueType = &TypeOf<quat>();
		break;
	case ScriptValueKind::Color:
		field.ValueType = info.Start.IsArray() && info.Start.AsArray().size() == 4 ? &TypeOf<vec4>() : &TypeOf<vec3>();
		field.IsColor = true;
		break;
	case ScriptValueKind::Entity:
		field.ValueType = &TypeOf<EntityId>();
		break;
	case ScriptValueKind::Asset:
		field.ValueType = &TypeOf<AssetId>();
		break;
	}
	return field;
}

std::string DescribeValid(const ScriptValueInfo& info)
{
	if (info.Kind == ScriptValueKind::Choice)
		return "one of " + JoinWords(info.Choices, "or");
	const Field field = MakeField(info);
	return DescribeValid(*field.ValueType, &field);
}

Result<ScriptValue> MakeScriptValue(const ScriptValueInfo& info, const Json& value)
{
	if (info.Kind == ScriptValueKind::Choice &&
		(!value.IsString() || std::ranges::find(info.Choices, value.AsString()) == info.Choices.end()))
		return value.ErrorHere(std::format("{} has to be {}, not {}.{}", info.Name, DescribeValid(info),
			value.DescribeValue(), value.IsString() ? Suggest(value.AsString(), info.Choices) : ""));
	const Field field = MakeField(info);
	AnyValue read(*field.ValueType);
	if (const Result<void> good = FromJson(*field.ValueType, read.Data(), value, info.Name, &field); !good)
		return good.GetError();
	ScriptValue out{.Name = info.Name};
	if (info.Kind == ScriptValueKind::Entity)
		out.Entity = *static_cast<const EntityId*>(read.Data());
	else if (info.Kind == ScriptValueKind::Asset)
		out.Asset = *static_cast<const AssetId*>(read.Data());
	else
		out.Value = ToJson(*field.ValueType, read.Data());
	return out;
}

Json ReadScriptValue(const ScriptValueInfo& info, const ScriptValue* value)
{
	if (!value)
		return info.Start;
	if (info.Kind == ScriptValueKind::Entity)
		return value->Entity ? Json(value->Entity.ToText()) : Json();
	if (info.Kind == ScriptValueKind::Asset)
		return value->Asset ? Json(value->Asset.ToText()) : Json();
	return value->Value;
}

} // namespace Engine
