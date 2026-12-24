#include "Engine/Script/ScriptBook.h"

#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Core/Text.h"
#include "Engine/Script/ScriptClass.h"
#include "Engine/Script/ScriptConvert.h"
#include "Engine/Script/ScriptForm.h"

#include <algorithm>
#include <format>

namespace Engine
{

const ScriptValueInfo* ScriptPage::Find(std::string_view name) const
{
	const auto found = std::ranges::find(Values, name, &ScriptValueInfo::Name);
	return found == Values.end() ? nullptr : &*found;
}

// Each time in a state of its own: what one script does wrong shall not be seen in the next.
ScriptPage ScriptBook::ReadPage(const std::string* text, const std::string& path, AssetId script, Kept* kept)
{
	try
	{
		return ReadInLua(text, path, script, kept);
	}
	catch (const ScriptBroken& broken)
	{
		ScriptPage page;
		page.Problem.push_back({{"Lua gave up: " + broken.Message, path}, {}});
		return page;
	}
}

ScriptPage ScriptBook::ReadInLua(const std::string* text, const std::string& path, AssetId script, Kept* kept)
{
	static const std::vector<ScriptFunction> s_None;
	ScriptState state(m_Assets, nullptr, 1, m_Functions ? *m_Functions : s_None);
	ScriptPage page;
	const AssetEntry* entry = m_Assets.Find(script);
	const bool isGood = text ? state.RunText(*text, path) : state.PushModule(*entry);
	if (kept)
	{
		// Also those that were found to be wrong: somebody may mend them.
		kept->ReadFrom.clear();
		for (const AssetId file : state.FilesRead())
			if (const AssetEntry* read = m_Assets.Find(file))
				kept->ReadFrom.push_back({file, read->Version});
	}
	if (!isGood)
	{
		page.Problem.push_back(state.TakeError());
		return page;
	}
	Result<ScriptOutline> outline = ReadOutline(state, -1, path);
	if (!outline)
	{
		page.Problem.push_back({outline.GetError(), {}});
		return page;
	}
	page.Values = std::move(outline->Values);
	page.Hints = std::move(outline->Hints);
	for (size_t i = 0; i < s_CallbackCount; i++)
		if (outline->Has[i])
			page.Callbacks.emplace_back(NameOf(static_cast<ScriptCallback>(i)));
	return page;
}

Result<AssetId> ScriptBook::Find(const std::string& path) const
{
	try
	{
		return FindAsset(m_Assets, path, Script::s_AssetKind);
	}
	catch (const ScriptFailure& failure)
	{
		return Error{failure.Message};
	}
}

const ScriptPage& ScriptBook::Read(AssetId script)
{
	Kept& kept = m_Pages[script];
	if (kept.SeenAt == m_Assets.Revision())
		return kept.Page;
	kept.SeenAt = m_Assets.Revision();

	const Result<const AssetEntry*> entry = m_Assets.Expect(script, Script::s_AssetKind);
	if (!entry)
	{
		kept.Page.Problem = {{entry.GetError(), {}}};
		kept.ReadFrom.clear();
		return kept.Page;
	}
	const auto isSame = [&](const std::pair<AssetId, uint32_t>& read)
	{
		const AssetEntry* file = m_Assets.Find(read.first);
		return file && file->Version == read.second;
	};
	if (kept.Page.Problem.empty() && !kept.ReadFrom.empty() && std::ranges::all_of(kept.ReadFrom, isSame))
		return kept.Page;
	ScriptPage page = ReadPage(nullptr, (*entry)->Path, script, &kept);
	if (page.Problem.empty())
		kept.Page = std::move(page);
	else
		kept.Page.Problem = std::move(page.Problem);
	return kept.Page;
}

ScriptPage ScriptBook::Check(const std::string& text, const std::string& path)
{
	return ReadPage(&text, path, {}, nullptr);
}

Result<ScriptValue> ScriptBook::Make(const ScriptValueInfo& info, const Json& value) const
{
	if (info.Kind != ScriptValueKind::Asset || !value.IsString())
		return MakeScriptValue(info, value);
	try
	{
		return ScriptValue{.Name = info.Name,
			.Asset = FindAsset(m_Assets, value.AsString(), info.AssetKind == AnyAssetKind ? "" : info.AssetKind)};
	}
	catch (const ScriptFailure& failure)
	{
		return Error{std::format("{}: {}", info.Name, failure.Message)};
	}
}

std::vector<std::string> ScriptBook::Check(const Scripts& scripts)
{
	std::vector<std::string> wrong;
	for (size_t i = 0; i < scripts.List.size(); i++)
	{
		const ScriptUse& use = scripts.List[i];
		if (!use.Script)
		{
			wrong.push_back(std::format("number {} of its Scripts names none", i + 1));
			continue;
		}
		const ScriptPage& page = Read(use.Script);
		if (!page.Problem.empty())
		{
			wrong.push_back(page.Problem.front().What.Describe());
			continue; // What its values are nobody knows now.
		}
		const AssetEntry* entry = m_Assets.Find(use.Script);
		for (const ScriptValue& value : use.Values)
			if (const ScriptValueInfo* info = page.Find(value.Name); !info)
				wrong.push_back(std::format(
					"{} has no value '{}' any more, so what is set for it does nothing", entry->Path, value.Name));
			else if (const Result<ScriptValue> good = Make(*info, ReadScriptValue(*info, &value)); !good)
				wrong.push_back(std::format("{} of {}: {}, so what the script says itself is taken", value.Name,
					entry->Path, good.GetError().Message));
	}
	return wrong;
}

Result<void> ScriptBook::SetValue(ScriptUse& use, const std::string& name, const Json& value)
{
	const AssetEntry* entry = m_Assets.Find(use.Script);
	if (!entry)
		return Error{"no script is named here"};
	const auto at = std::ranges::find(use.Values, name, &ScriptValue::Name);
	if (value.IsNull())
	{
		if (at != use.Values.end())
			use.Values.erase(at);
		return {};
	}
	const ScriptPage& page = Read(use.Script);
	if (const size_t dot = name.find('.'); dot != std::string::npos)
		if (const ScriptValueInfo* whole = page.Find(name.substr(0, dot)))
		{
			const ScriptForm form({*whole});
			const ScriptForm::Filled filled = form.Fill(&use);
			const Result<ValueRef> part = FindValue(form.Description(), filled.get(), name, "Values");
			if (!part)
				return part.GetError();
			if (const Result<void> good = FromJson(*part->ValueType, part->Value, value, name, part->Limits); !good)
				return good;
			return SetValue(use, whole->Name, ToJson(*form.Description().Fields[0].ValueType, filled.get()));
		}
	const ScriptValueInfo* info = page.Find(name);
	if (!info && !page.Problem.empty())
		return Error{std::format("what {} wants to be given is not known, because it cannot be used: {}", entry->Path,
			page.Problem.front().What.Describe())};
	if (!info)
	{
		std::vector<std::string> known;
		for (const ScriptValueInfo& each : page.Values)
			known.push_back(each.Name);
		return Error{std::format("{} has no value '{}'.{}{}", entry->Path, name, Suggest(name, known),
			known.empty() ? " It has none at all: they are what its table Values lists"
						  : " There are " + JoinWords(known))};
	}
	Result<ScriptValue> made = Make(*info, value);
	if (!made)
		return made.GetError();
	if (at != use.Values.end())
		use.Values.erase(at);
	if (ReadScriptValue(*info, &*made) == info->Start)
		return {};
	// In the order of the script, so that it does not matter in which they were set.
	const auto place = [&](const ScriptValue& set)
	{
		const ScriptValueInfo* known = page.Find(set.Name);
		return known ? known - page.Values.data() : static_cast<ptrdiff_t>(page.Values.size());
	};
	const auto before = std::ranges::upper_bound(use.Values, place(*made), {}, place);
	use.Values.insert(before, made.Take());
	return {};
}

} // namespace Engine
