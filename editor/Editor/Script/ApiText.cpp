#include "Editor/Script/ApiText.h"

#include "Engine/Core/File.h"
#include "Engine/Core/Text.h"
#include "Engine/Reflect/Type.h"
#include "Engine/World/ComponentRegistry.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <set>

namespace Engine::Editor
{

namespace
{

// What a value of this type is in a script.
std::string NameInLua(const Type& type, const Field* field = nullptr)
{
	switch (type.Kind)
	{
	case TypeKind::Bool:
		return "boolean";
	case TypeKind::Integer:
		return "integer";
	case TypeKind::Real:
		return "number";
	case TypeKind::String:
		return "string";
	case TypeKind::Vector:
		return std::format("Vec{}", type.Count);
	case TypeKind::Rotation:
		return "Rotation";
	case TypeKind::Entity:
		return "Entity";
	case TypeKind::Asset:
		return field && field->AssetKind != AnyAssetKind ? field->AssetKind : "Asset";
	case TypeKind::List:
		return "list of " + NameInLua(*type.Element, field);
	case TypeKind::Any:
		return "any";
	case TypeKind::Shared:
		return "table"; // Large data that scripts do not get at.
	default:
		return type.Name;
	}
}

std::string OnOneLine(std::string text) // For a table of Markdown.
{
	for (size_t at = 0; (at = text.find('|', at)) != std::string::npos; at += 2)
		text.insert(at, "\\");
	std::ranges::replace(text, '\n', ' ');
	return text;
}

// "number, 0 to 20 m/s", ""Easy" or "Hard"": what is valid.
std::string ValidOf(const Field& field)
{
	if (field.ValueType->Kind == TypeKind::Enum)
	{
		std::vector<std::string> names;
		for (const EnumValue& value : field.ValueType->Values)
			names.push_back(std::format("\"{}\"", value.Name));
		return JoinWords(names, "or");
	}
	std::string out = NameInLua(*field.ValueType, &field);
	const bool hasMin = std::isfinite(field.Min), hasMax = std::isfinite(field.Max);
	if (hasMin && hasMax)
		out += std::format(", {:.15g} to {:.15g}", field.Min, field.Max);
	else if (hasMin || hasMax)
		out += std::format(", at {} {:.15g}", hasMin ? "least" : "most", hasMin ? field.Min : field.Max);
	if (!field.Unit.empty())
		out += (hasMin || hasMax ? " " : " in ") + field.Unit;
	return out;
}

const ApiOwner* FindOwner(std::string_view name)
{
	const std::vector<ApiOwner>& owners = GetScriptApi().Owners;
	const auto found = std::ranges::find(owners, name, &ApiOwner::Name);
	return found == owners.end() ? nullptr : &*found;
}

// The described tables that functions take and give, without repetitions, in the order in which they are met.
std::vector<const Type*> TablesOfApi()
{
	std::vector<const Type*> all;
	const auto add = [&](const Type* type)
	{
		if (type && std::ranges::find(all, type) == all.end())
			all.push_back(type);
	};
	for (const ApiEntry& entry : GetScriptApi().Entries)
	{
		for (const ApiParameter& parameter : entry.Parameters)
			add(parameter.Fields);
		add(entry.ReturnedFields);
	}
	return all;
}

Json DescribeFields(const Type& type)
{
	Json fields = Json::MakeObject();
	for (const Field& field : type.Fields)
	{
		fields.Set(field.Name, ValidOf(field) + (field.Note.empty() ? "" : ". " + field.Note));
	}
	return fields;
}

bool Has(std::string_view text, std::string_view part) // Whatever the case.
{
	const auto low = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
	return !std::ranges::search(text, part, {}, low, low).empty();
}

} // namespace

std::string SignatureOf(const ApiEntry& entry)
{
	std::string out = entry.Owner;
	const ApiOwner* owner = FindOwner(entry.Owner);
	const bool isTable = owner && (owner->Is == ApiOwner::Kind::Table || entry.Kind == ApiKind::Function);
	if (owner && owner->Is == ApiOwner::Kind::Script)
		out = "self";
	else if (!isTable && !out.empty())
		out[0] = out[0] >= 'A' && out[0] <= 'Z' ? static_cast<char>(out[0] + 32) : out[0];
	if (!out.empty())
		out += entry.Kind == ApiKind::Method || entry.Kind == ApiKind::Callback ? ':' : '.';
	out += entry.Name;
	if (entry.Kind == ApiKind::Field)
		return std::format("{}: {}", out, entry.Returns);
	out += '(';
	for (size_t i = 0; i < entry.Parameters.size(); i++)
	{
		const ApiParameter& parameter = entry.Parameters[i];
		out +=
			std::format("{}{}{}: {}", i ? ", " : "", parameter.Name, parameter.IsOptional ? "?" : "", parameter.Type);
	}
	out += ')';
	return entry.Returns.empty() ? out : out + ": " + entry.Returns;
}

std::string SignatureOf(const ScriptFunction& function)
{
	std::string out = function.Describe();
	if (!function.Arguments)
		out += "()";
	else
	{
		std::string fields;
		for (const Field& field : function.Arguments->Fields)
			fields +=
				std::format("{}{}: {}", fields.empty() ? "" : ", ", field.Name, NameInLua(*field.ValueType, &field));
		out += "{ " + fields + " }";
	}
	return function.Answer ? out + ": " + function.Answer->Name : out;
}

Json DescribeApi(std::string_view find, const std::vector<ScriptFunction>& functions)
{
	const ScriptApi& api = GetScriptApi();
	Json out = Json::MakeObject();
	if (find.empty())
	{
		for (const ApiOwner& owner : api.Owners)
		{
			Json names = Json::MakeArray();
			for (const ApiEntry& entry : api.Entries)
				if (entry.Owner == owner.Name)
					names.Append(entry.Name);
			const bool isObject = owner.Is == ApiOwner::Kind::Object || owner.Is == ApiOwner::Kind::Component;
			out.Set(owner.Name.empty() ? "Names of their own"
					: isObject         ? "Every " + owner.Name
									   : owner.Name,
				Json::MakeObject({{"Note", owner.Note}, {"Has", std::move(names)}}));
		}
		if (Json* plugins = out.Find("Plugins"))
		{
			Json names = Json::MakeArray();
			for (const ScriptFunction& function : functions)
				names.Append(function.Describe());
			plugins->Set("Has", std::move(names));
		}
		Json lua = Json::MakeArray();
		for (const std::string& name : api.FromLua)
			lua.Append(name);
		out.Set("Lua's own", std::move(lua));
		return out;
	}

	Json entries = Json::MakeArray(), tables = Json::MakeObject();
	const auto addTable = [&](const Type* type)
	{
		if (type && !tables.Find(type->Name))
			tables.Set(type->Name, DescribeFields(*type));
	};
	for (const ApiEntry& entry : api.Entries)
	{
		const std::string call = SignatureOf(entry);
		if (!Has(call, find) && !Has(entry.Note, find))
			continue;
		Json one = Json::MakeObject({{"Call", call}});
		if (!entry.Note.empty())
			one.Set("Note", entry.Note);
		if (entry.Kind == ApiKind::Field)
			one.Set("CanBeSet", entry.CanSet);
		entries.Append(std::move(one));
		for (const ApiParameter& parameter : entry.Parameters)
			addTable(parameter.Fields);
		addTable(entry.ReturnedFields);
	}
	for (const ScriptFunction& function : functions)
	{
		const std::string call = SignatureOf(function);
		if (!Has(call, find) && !Has(function.Note, find))
			continue;
		entries.Append(Json::MakeObject({{"Call", call}, {"Note", function.Note}}));
		addTable(function.Arguments);
		addTable(function.Answer);
	}
	out.Set("Found", std::move(entries));
	if (!tables.AsObject().empty())
		out.Set("Tables", std::move(tables));
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------

namespace
{

void WriteEntries(std::string& out, std::string_view owner)
{
	bool isFirst = true;
	for (const ApiEntry& entry : GetScriptApi().Entries)
	{
		if (entry.Owner != owner)
			continue;
		if (isFirst)
			out += "\n| | |\n|---|---|\n";
		isFirst = false;
		std::string note = entry.Note;
		if (entry.Kind == ApiKind::Field && entry.CanSet)
			note += note.empty() ? "Can be set." : " Can be set.";
		out += std::format("| `{}` | {} |\n", OnOneLine(SignatureOf(entry)), OnOneLine(note));
	}
}

void WriteFields(std::string& out, const Type& type)
{
	if (type.Fields.empty())
		return;
	out += "\n| Field | Type | |\n|---|---|---|\n";
	for (const Field& field : type.Fields)
		out += std::format("| `{}` | {} | {} |\n", field.Name, OnOneLine(ValidOf(field)), OnOneLine(field.Note));
}

// Structs that lie in others, without those that have a chapter already.
void GatherInner(const Type& type, std::vector<const Type*>& all, std::set<const Type*>& known)
{
	for (const Field& field : type.Fields)
	{
		const Type* inner = field.ValueType;
		while (inner->Kind == TypeKind::List)
			inner = inner->Element;
		if (inner->Kind != TypeKind::Struct || !known.insert(inner).second)
			continue;
		all.push_back(inner);
		GatherInner(*inner, all, known);
	}
}

} // namespace

std::string WriteApiReference(const ComponentRegistry& components)
{
	const ScriptApi& api = GetScriptApi();
	std::string out =
		"# What scripts can do\n\n"
		"This file is made from the engine's bindings: do not change it by hand. A test compares the two and writes a "
		"new one to `tests/Output` when they differ. How scripts are written is told by [LUA.md](LUA.md).\n\n"
		"`name?` may be left out, and a result with `?` may be `nil`. Wherever an asset is wanted its path does as "
		"well: "
		"`\"Sounds/Shot.wav\"`.\n";
	const auto heading = [&](std::string_view text, std::string_view note)
	{
		out += std::format("\n## {}\n", text);
		if (!note.empty())
			out += std::format("\n{}{}\n", note, note.ends_with('.') ? "" : ".");
	};
	for (const ApiOwner& owner : api.Owners)
	{
		if (owner.Is == ApiOwner::Kind::Component)
			continue;
		heading(owner.Name.empty() ? "Names of their own" : owner.Name, owner.Note);
		WriteEntries(out, owner.Name);
	}
	heading("Tables", "What some functions take or give. All fields of what they take may be left out");
	for (const Type* type : TablesOfApi())
	{
		if (components.FindKey(type->Key))
			continue;
		out += std::format("\n### {}\n", type->Name);
		if (!type->Note.empty())
			out += std::format("\n{}.\n", type->Note);
		WriteFields(out, *type);
	}
	heading("Components",
		"What an entity has is there by its name, `entity.Body`, or `nil`. All of it can be read and set, unless it "
		"stands among what is there while a game is played and does not say that it can be");
	std::vector<const Type*> inner;
	std::set<const Type*> known;
	for (const ComponentType* component : components.All())
	{
		const Type& type = component->Description;
		out += std::format("\n### {}\n", component->Name);
		if (!type.Note.empty())
			out += std::format("\n{}.\n", type.Note);
		WriteFields(out, type);
		if (std::ranges::any_of(api.Entries, [&](const ApiEntry& entry) { return entry.Owner == component->Name; }))
			out += "\nWhile a game is played:\n";
		WriteEntries(out, component->Name);
		known.insert(&type);
		GatherInner(type, inner, known);
	}
	heading("Parts of components", "What lies in a component, or in a list of one");
	for (const Type* type : inner)
	{
		out += std::format("\n### {}\n", type->Name);
		if (!type->Note.empty())
			out += std::format("\n{}.\n", type->Note);
		WriteFields(out, *type);
	}
	heading("Lua's own", "These are there as [Lua's manual](https://www.lua.org/manual/5.4/manual.html#6) tells. What "
						 "is not named here is not there: files, programs, modules of the system");
	std::map<std::string, std::string> libraries;
	for (const std::string& name : api.FromLua)
	{
		const size_t dot = name.find('.');
		std::string& list = libraries[dot == std::string::npos ? "" : name.substr(0, dot)];
		list += std::format("{}`{}`", list.empty() ? "" : ", ", name);
	}
	out += '\n';
	for (const auto& [library, names] : libraries)
		out += std::format("- {}\n", names);
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------

namespace
{

// "Sound" is the kind of an asset here, but also a table with functions.
std::string HintOf(std::string type)
{
	if (type.starts_with("list of "))
		return HintOf(type.substr(8)) + "[]";
	if (type.ends_with('?'))
		return HintOf(type.substr(0, type.size() - 1)) + "|nil";
	if (type == "Vector" || type == "any" || type == "table" || type == "function" || type == "string" ||
		type == "number" || type == "integer" || type == "boolean" || type == "Entity" || type == "Rotation" ||
		type == "Timer" || type == "PlayingSound" || type == "Script" || type.starts_with("Vec"))
		return type;
	if (type == "component" || type == "Component")
		return "Component";
	if (type.find(',') != std::string::npos)
		return type;
	const ScriptApi& api = GetScriptApi();
	const bool isTable = std::ranges::any_of(TablesOfApi(), [&](const Type* each) { return each->Name == type; });
	const bool isComponent = std::ranges::any_of(
		api.Owners, [&](const ApiOwner& owner) { return owner.Is == ApiOwner::Kind::Component && owner.Name == type; });
	return isTable || isComponent ? type : "Asset|string"; // Any other is a kind of asset.
}

std::string HintOf(const Type& type, const Field* field = nullptr)
{
	switch (type.Kind)
	{
	case TypeKind::Asset:
		return "Asset|string";
	case TypeKind::List:
		return HintOf(*type.Element, field) + "[]|List";
	case TypeKind::Struct:
		return type.Name;
	case TypeKind::Enum:
	{
		std::string names;
		for (const EnumValue& value : type.Values)
			names += std::format("{}\"{}\"", names.empty() ? "" : "|", value.Name);
		return names;
	}
	default:
		return NameInLua(type, field);
	}
}

void WriteHintNote(std::string& out, std::string note)
{
	std::ranges::replace(note, '\n', ' ');
	if (!note.empty())
		out += std::format("---{}\n", note);
}

void WriteClass(std::string& out, const Type& type, std::string_view base)
{
	WriteHintNote(out, type.Note);
	out += std::format("---@class {}{}\n", type.Name, base.empty() ? "" : ": " + std::string(base));
	for (const Field& field : type.Fields)
	{
		// The type stands before it already.
		std::string note = field.ValueType->Kind == TypeKind::Enum
							   ? std::string()
							   : ValidOf(field).substr(NameInLua(*field.ValueType, &field).size());
		note.erase(0, note.find_first_not_of(", "));
		note += (note.empty() || field.Note.empty() ? "" : ". ") + field.Note;
		std::ranges::replace(note, '\n', ' ');
		out += std::format("---@field {} {} {}\n", field.Name, HintOf(*field.ValueType, &field), note);
	}
}

void WriteFunctions(std::string& out, const ApiOwner& owner)
{
	for (const ApiEntry& entry : GetScriptApi().Entries)
	{
		if (entry.Owner != owner.Name || entry.Kind == ApiKind::Field)
			continue;
		out += '\n';
		WriteHintNote(out, entry.Note);
		std::string parameters;
		for (const ApiParameter& parameter : entry.Parameters)
		{
			const std::string name = parameter.Name == "function" ? "run" : parameter.Name;
			out += std::format("---@param {}{} {}\n", name, parameter.IsOptional ? "?" : "", HintOf(parameter.Type));
			parameters += (parameters.empty() ? "" : ", ") + name;
		}
		for (std::string rest = entry.Returns; !rest.empty();)
		{
			const size_t comma = rest.find(", ");
			out += std::format("---@return {}\n", HintOf(rest.substr(0, comma)));
			rest = comma == std::string::npos ? "" : rest.substr(comma + 2);
		}
		const bool isMethod = entry.Kind == ApiKind::Method || entry.Kind == ApiKind::Callback;
		out += std::format("function {}{}({}) end\n",
			owner.Name.empty() ? entry.Name : owner.Name + (isMethod ? ":" : ".") + entry.Name, "", parameters);
	}
}

} // namespace

std::string WriteApiHints(const ComponentRegistry& components, const std::vector<ScriptFunction>& functions)
{
	const ScriptApi& api = GetScriptApi();
	std::string out = "---@meta\n"
					  "-- Made by the editor, for text editors that complete names with it (Script.WriteHints). "
					  "Nothing of it runs.\n\n";
	// Vectors have no type of their own in the bindings: each has as many numbers as its name says.
	static constexpr const char* s_Numbers[] = {"x", "y", "z", "w"};
	for (int count = 2; count <= 4; count++)
	{
		out += std::format("---@class Vec{}: Vector\n", count);
		for (int i = 0; i < count; i++)
			out += std::format("---@field {} number\n", s_Numbers[i]);
		for (const char* operation : {"add", "sub", "mul", "div"})
			out += std::format("---@operator {}(Vec{}): Vec{}\n", operation, count, count);
		out += std::format(
			"---@operator mul(number): Vec{0}\n---@operator div(number): Vec{0}\n---@operator unm: Vec{0}\n\n", count);
	}
	std::set<const Type*> known;
	for (const ComponentType* component : components.All())
		known.insert(&component->Description);
	for (const Type* type : TablesOfApi())
		if (known.insert(type).second)
		{
			WriteClass(out, *type, {});
			out += '\n';
		}
	std::vector<const Type*> inner;
	std::string classes;
	for (const ComponentType* component : components.All())
	{
		if (component->Name.find('/') != std::string::npos)
			continue; // A name with a slash is none in Lua: entity["example.wind/Wind"].
		WriteClass(classes, component->Description, "Component");
		for (const ApiEntry& entry : api.Entries)
			if (entry.Owner == component->Name && entry.Kind == ApiKind::Field)
				classes += std::format("---@field {} {} {}\n", entry.Name, HintOf(entry.Returns), entry.Note);
		classes += std::format("local {} = {{}}\n", component->Name);
		if (const ApiOwner* owner = FindOwner(component->Name))
			WriteFunctions(classes, *owner);
		classes += '\n';
		GatherInner(component->Description, inner, known);
	}
	for (const Type* type : inner)
	{
		WriteClass(out, *type, {});
		out += '\n';
	}
	for (const ApiOwner& owner : api.Owners)
	{
		if (owner.Is == ApiOwner::Kind::Component)
			continue;
		WriteHintNote(out, owner.Note);
		if (!owner.Name.empty())
		{
			const bool isType = owner.Is != ApiOwner::Kind::Table;
			if (isType)
				out += owner.Is == ApiOwner::Kind::Open ? std::string("---@type table\n")
														: std::format("---@class {}\n", owner.Name);
			for (const ApiEntry& entry : api.Entries)
				if (entry.Owner == owner.Name && entry.Kind == ApiKind::Field)
					out += std::format("---@field {} {} {}\n", entry.Name, HintOf(entry.Returns), entry.Note);
			if (owner.Name == "Entity")
				for (const ComponentType* component : components.All())
					if (component->Name.find('/') == std::string::npos)
						out += std::format("---@field {0} {0}|nil\n", component->Name);
			// By scripts, under this name.
			const bool isSeen = !isType || owner.Is == ApiOwner::Kind::Open || owner.Name == "Rotation";
			if (owner.Name != "math")
				out += std::format("{}{} = {{}}\n", isSeen ? "" : "local ", owner.Name);
		}
		WriteFunctions(out, owner);
		out += '\n';
	}
	out += classes;
	std::string last;
	for (const ScriptFunction& function : functions)
	{
		for (const Type* type : {function.Arguments, function.Answer})
			if (type && known.insert(type).second)
			{
				WriteClass(out, *type, {});
				out += '\n';
			}
		if (std::exchange(last, function.Owner) != function.Owner)
			out += std::format("Plugins[\"{}\"] = {{}}\n\n", function.Owner);
		WriteHintNote(out, function.Note);
		if (function.Arguments)
			out += std::format("---@param arguments? {}\n", function.Arguments->Name);
		if (function.Answer)
			out += std::format("---@return {}\n", function.Answer->Name);
		out += std::format("{} = function({}) end\n\n", function.Describe(), function.Arguments ? "arguments" : "");
	}
	return out;
}

Result<bool> WriteHintFiles(const std::filesystem::path& project, const ComponentRegistry& components,
	const std::vector<ScriptFunction>& functions)
{
	// Scripts name others by their paths from the project's folder, with slashes, and see none of what can reach files
	// or programs.
	static constexpr const char* s_Settings = R"({
	"runtime.version": "Lua 5.4",
	"runtime.path": ["?.lua"],
	"runtime.pathStrict": true,
	"runtime.builtin": {"debug": "disable", "io": "disable", "os": "disable", "package": "disable"},
	"completion.requireSeparator": "/",
	"workspace.library": [".lua-api"]
}
)";
	bool isNew = false;
	const auto write = [&](const char* name, const std::string& text) -> Result<void>
	{
		const std::filesystem::path file = project / name;
		if (const Result<std::string> before = ReadTextFile(file); before && *before == text)
			return {};
		isNew = true;
		return WriteTextFile(file, text);
	};
	std::error_code code;
	if (!std::filesystem::exists(project / ".luarc.json", code))
		if (const Result<void> good = write(".luarc.json", s_Settings); !good)
			return good.GetError();
	if (const Result<void> good = write(".lua-api/engine.lua", WriteApiHints(components, functions)); !good)
		return good.GetError();
	return isNew;
}

} // namespace Engine::Editor
