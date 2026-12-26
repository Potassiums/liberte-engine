#include "Engine/Script/ScriptClass.h"

#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Core/Text.h"
#include "Engine/Script/ScriptConvert.h"

#include <sol/sol.hpp>

#include <algorithm>
#include <cstring>
#include <format>

namespace Engine
{

const char* NameOf(ScriptCallback callback)
{
	static constexpr const char* s_Names[] = {"Create", "FixedUpdate", "OnTouch", "OnTouchEnd", "OnJointBreak",
		"OnEvent", "OnClick", "Update", "OnReload", "Destroy"};
	static_assert(std::size(s_Names) == s_CallbackCount);
	return s_Names[static_cast<size_t>(callback)];
}

uint64_t& CallsOf(ScriptCallback callback)
{
	static std::array<uint64_t, s_CallbackCount> s_Calls{};
	return s_Calls[static_cast<size_t>(callback)];
}

bool ScriptOutline::IsAnything() const
{
	return !Values.empty() || std::ranges::find(Has, true) != Has.end();
}

namespace
{

// What a script has besides, so none of its values can be called that.
const std::vector<std::string> s_Taken = {"Entity", "Values", "After", "Every", "Run"};

struct RowReader
{
	ScriptState& State;
	lua_State* L;
	std::string Where; // "Values, the third: "

	[[noreturn]] void Fail(const std::string& message) const { FailScript(Where + message); }

	double Number(const sol::table& row, const char* name, double otherwise) const
	{
		const sol::object value = row[name];
		if (value == sol::lua_nil)
			return otherwise;
		if (value.get_type() != sol::type::number)
			Fail(std::format("{} has to be a number", name));
		return value.as<double>();
	}
	std::string Text(const sol::table& row, const char* name) const
	{
		const sol::object value = row[name];
		if (value == sol::lua_nil)
			return {};
		if (value.get_type() != sol::type::string)
			Fail(std::format("{} has to be a text", name));
		return value.as<std::string>();
	}

	void CheckKeys(const sol::table& row) const
	{
		static const std::vector<std::string> s_Known = {"Choices", "Kind", "Max", "Min", "Note", "Unit", "Whole"};
		for (const auto& [key, value] : row)
		{
			if (key.get_type() != sol::type::string)
				continue;
			const std::string name = key.as<std::string>();
			if (std::ranges::find(s_Known, name) == s_Known.end())
				Fail(std::format(
					"there is no '{}' here.{} There are {}", name, Suggest(name, s_Known), JoinWords(s_Known)));
		}
		if (row.size() > 2)
			Fail("has more than a name and a start value. What else there is to say has a name: Min = 0");
	}

	void CheckKind(const std::string& kind) const
	{
		std::vector<std::string> known = {"Entity", "Mesh", "Skeleton", std::string(AnyAssetKind)};
		const auto add = [&](const std::string& each)
		{
			if (std::ranges::find(known, each) == known.end())
				known.push_back(each);
		};
		for (const AssetImporter& importer : State.Assets().Importers())
			add(importer.Kind);
		for (const AssetEntry* entry : State.Assets().All())
			add(entry->Kind);
		std::ranges::sort(known);
		if (std::ranges::find(known, kind) == known.end())
			Fail(std::format("there is no Kind \"{}\".{} There are {}", kind, Suggest(kind, known), JoinWords(known)));
	}

	void ReadStart(const sol::table& row, ScriptValueInfo& info) const
	{
		const std::string kind = Text(row, "Kind");
		const sol::object start = row[2];
		if (!kind.empty())
		{
			CheckKind(kind);
			info.Kind = kind == "Entity" ? ScriptValueKind::Entity : ScriptValueKind::Asset;
			if (info.Kind == ScriptValueKind::Asset)
				info.AssetKind = kind;
			else if (start != sol::lua_nil)
				Fail("no entity is there yet when a script begins: only a scene can name one");
		}
		start.push(L);
		const int at = lua_gettop(L);
		const LuaVector* vector = ObjectAt<LuaVector>(L, at, ObjectKind::Vector);
		const LuaAsset* asset = ObjectAt<LuaAsset>(L, at, ObjectKind::Asset);
		if (!kind.empty())
			; // It says all.
		else if (start.get_type() == sol::type::number)
			info.Kind = row.get_or("Whole", false) ? ScriptValueKind::Whole : ScriptValueKind::Number;
		else if (start.get_type() == sol::type::boolean)
			info.Kind = ScriptValueKind::Switch;
		else if (start.get_type() == sol::type::string)
			info.Kind = info.Choices.empty() ? ScriptValueKind::Text : ScriptValueKind::Choice;
		else if (vector)
			info.Kind = vector->IsColor      ? ScriptValueKind::Color
						: vector->Count == 2 ? ScriptValueKind::Vector2
						: vector->Count == 3 ? ScriptValueKind::Vector3
											 : ScriptValueKind::Vector4;
		else if (ObjectAt<LuaRotation>(L, at, ObjectKind::Rotation))
			info.Kind = ScriptValueKind::Rotation;
		else if (asset)
		{
			info.Kind = ScriptValueKind::Asset;
			const AssetEntry* entry = State.Assets().Find(asset->Id);
			info.AssetKind = entry ? entry->Kind : std::string(AnyAssetKind);
		}
		else if (start == sol::lua_nil)
			Fail("needs a start value, or a Kind: \"Entity\", \"Sound\" or another kind of asset");
		else
			Fail(DescribeAt(L, at) + " cannot be a start value");

		const Field field = MakeField(info);
		info.Start = ToJson(L, at, field.ValueType, &field, {info.Name});
		lua_pop(L, 1);
	}

	ScriptValueInfo Read(const sol::table& row) const
	{
		ScriptValueInfo info;
		if (row[1].get_type() != sol::type::string)
			Fail("has to begin with a name: {\"Speed\", 4}");
		info.Name = row[1].get<std::string>();
		if (!IsGoodName(info.Name))
			Fail(std::format("'{}' cannot be a name: letters and digits, a letter first", info.Name));
		CheckKeys(row);
		info.Min = Number(row, "Min", info.Min);
		info.Max = Number(row, "Max", info.Max);
		info.Unit = Text(row, "Unit");
		info.Note = Text(row, "Note");
		if (const sol::object choices = row["Choices"]; choices != sol::lua_nil)
		{
			if (choices.get_type() == sol::type::table)
				for (size_t i = 1; i <= choices.as<sol::table>().size(); i++)
					if (const sol::object choice = choices.as<sol::table>()[i]; choice.get_type() == sol::type::string)
						info.Choices.push_back(choice.as<std::string>());
			if (info.Choices.empty())
				Fail("Choices has to be a list of texts");
		}
		ReadStart(row, info);
		if (info.Start.IsNull())
			return info;
		if (const Result<ScriptValue> good = MakeScriptValue(info, info.Start); !good)
			Fail(good.GetError().Message);
		return info;
	}
};

void ReadValues(ScriptState& state, const sol::table& script, ScriptOutline& out)
{
	const sol::object values = script["Values"];
	if (values == sol::lua_nil)
		return;
	if (values.get_type() != sol::type::table)
		FailScript("Values has to be a list: { {\"Speed\", 4}, {\"Name\", \"Bob\"} }");
	const auto list = values.as<sol::table>();
	for (const auto& [key, value] : list)
		if (key.get_type() != sol::type::number)
			FailScript(
				"Values has to be a list, so that they have an order: { {\"Speed\", 4} } instead of { Speed = 4 }");
	lua_State* L = state.Current();
	const int top = lua_gettop(L);
	luaL_checkstack(L, 40, "too many values"); // sol2 does not ask for its own.
	for (size_t i = 1; i <= list.size(); i++)
	{
		lua_settop(L, top);
		RowReader reader{state, L, std::format("Values, number {}: ", i)};
		const sol::object row = list[i];
		if (row.get_type() != sol::type::table)
			reader.Fail("has to be a list of its own: {\"Speed\", 4}");
		ScriptValueInfo info = reader.Read(row.as<sol::table>());
		if (std::ranges::find(out.Values, info.Name, &ScriptValueInfo::Name) != out.Values.end())
			reader.Fail(std::format("there is a '{}' already", info.Name));
		if (std::ranges::find(s_Taken, info.Name) != s_Taken.end())
			reader.Fail(
				std::format("every script has something called '{}' already, so it needs another name", info.Name));
		if (script[info.Name] != sol::lua_nil)
			reader.Fail(std::format("the script has something else called '{}'", info.Name));
		out.Values.push_back(std::move(info));
	}
}

} // namespace

static ScriptOutline ReadScript(ScriptState& state, lua_State* L) // It lies at 1.
{
	const int index = 1;
	ScriptOutline out;
	if (lua_type(L, index) != LUA_TTABLE)
		FailScript(lua_isnoneornil(L, index)
					   ? "has to end by returning its table: 'return Player', if it is called that"
					   : std::format("has to return a table, not {}", DescribeAt(L, index)));
	const sol::table script(L, index);
	std::vector<std::string> known;
	for (size_t i = 0; i < s_CallbackCount; i++)
	{
		known.emplace_back(NameOf(static_cast<ScriptCallback>(i)));
		const sol::object function = script[known.back()];
		if (function != sol::lua_nil && function.get_type() != sol::type::function)
			FailScript(std::format("'{}' has to be a function: the engine calls it", known.back()));
		out.Has[i] = function != sol::lua_nil;
	}
	ReadValues(state, script, out);
	std::vector<std::string> names;
	for (const auto& [key, value] : script)
		if (key.get_type() == sol::type::string && value.get_type() == sol::type::function)
			names.push_back(key.as<std::string>());
	std::ranges::sort(names);
	for (const std::string& name : names)
		if (std::ranges::find(known, name) == known.end() && std::ranges::find(s_Taken, name) == s_Taken.end())
			if (const std::string hint = Suggest(name, known); !hint.empty())
				out.Hints.push_back(std::format("the engine never calls '{}'.{}", name, hint));
	return out;
}

Result<ScriptOutline> ReadOutline(ScriptState& state, int index, const std::string& path)
{
	Result<ScriptOutline> out = ScriptOutline();
	lua_pushvalue(state.Current(), index);
	const bool isRead = state.Read(
		[&](lua_State* L)
		{
			try
			{
				out = ReadScript(state, L);
			}
			catch (const ScriptFailure& failure)
			{
				out = Error{failure.Message, path};
			}
		});
	return isRead ? out : state.TakeError().What;
}

void PushScriptValue(lua_State* L, const ScriptValueInfo& info, const Json& value)
{
	const Field field = MakeField(info);
	AnyValue read(*field.ValueType);
	// What cannot be used any more, because the script wants something else now, is as if it were not there.
	if (!value.IsNull() && !FromJson(*field.ValueType, read.Data(), value, info.Name, &field) && !info.Start.IsNull())
		(void)FromJson(*field.ValueType, read.Data(), info.Start, info.Name);
	if (info.Kind == ScriptValueKind::Color)
	{
		vec4 color(0.0f);
		const int count = field.ValueType->Count;
		std::memcpy(&color, read.Data(), sizeof(float) * count);
		PushVector(L, color, count, true);
		return;
	}
	PushValue(L, *field.ValueType, read.Data());
}

} // namespace Engine
