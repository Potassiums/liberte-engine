#include "Editor/Window/ScriptRows.h"

#include "Editor/Window/CreateMenu.h"
#include "Editor/Window/ItemBook.h"
#include "Editor/Window/ScriptEditorMenu.h"
#include "Engine/Core/File.h"
#include "Engine/Game/Simulation.h"
#include "Engine/Script/ScriptForm.h"

#include <imgui_internal.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <charconv>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

// Scripts are written while the game is played as well, when nothing else can be changed.
class AlwaysEnabled
{
public:
	AlwaysEnabled()
		: m_WasDisabled((ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_Disabled) != 0)
	{
		if (m_WasDisabled)
			ImGui::BeginDisabledOverrideReenable();
	}
	~AlwaysEnabled()
	{
		if (m_WasDisabled)
			ImGui::EndDisabledOverrideReenable();
	}
	AlwaysEnabled(const AlwaysEnabled&) = delete;
	AlwaysEnabled& operator=(const AlwaysEnabled&) = delete;

private:
	bool m_WasDisabled;
};

Json OfScript(const std::vector<EntityId>& entities, AssetId script)
{
	return Json::MakeObject({{"Entities", ToJson(entities)}, {"Script", script.ToText()}});
}

// Where the component Scripts has a script, or one of its values.
std::string PathOf(AssetId script, std::string_view value = {})
{
	const std::string path = std::format("List[{}]", script.ToText());
	return value.empty() ? path : std::format("{}.Values[{}]", path, value);
}

void DrawFaintLine(const char* text)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const ImVec2 at(window->InnerRect.Min.x + Pixels(10), ImGui::GetCursorScreenPos().y);
	TextIn(window->DrawList, at, {window->InnerRect.Max.x - Pixels(8), at.y + RowHeight()}, text, s_Colors.Faint);
	ImGui::Dummy({1, RowHeight()});
}

} // namespace

std::vector<ScriptPlaceInText> FindScriptPlaces(const AssetDatabase& assets, std::string_view text)
{
	constexpr std::string_view mark = ".lua:";
	std::vector<ScriptPlaceInText> places;
	for (size_t at = text.find(mark); at != std::string_view::npos; at = text.find(mark, at + 1))
	{
		int line = 0;
		const char* number = text.data() + at + mark.size();
		if (std::from_chars(number, text.data() + text.size(), line).ec != std::errc() || line < 1)
			continue;
		// Its path can have spaces in it, so the longest one that a script has is meant.
		const size_t end = at + mark.size() - 1;
		size_t from = text.rfind('\n', at);
		from = from == std::string_view::npos ? 0 : from + 1;
		for (; from < at; from++)
		{
			const std::string path(text.substr(from, end - from));
			const AssetEntry* entry = assets.FindFile(path);
			if (!entry || entry->Kind != Script::s_AssetKind)
				continue;
			const auto isSame = [&](const ScriptPlaceInText& known)
			{ return known.Script == entry->Id && known.Line == line; };
			if (std::ranges::none_of(places, isSame))
				places.push_back({entry->Id, path, line});
			break;
		}
	}
	return places;
}

void DrawScriptProblem(Workspace& workspace, const char* id, const std::string& text, bool isError)
{
	const AlwaysEnabled scope;
	ImGuiWindow* window = ImGui::GetCurrentWindow();
	ImDrawList* list = window->DrawList;
	const float left = window->InnerRect.Min.x, right = window->InnerRect.Max.x, glyph = Pixels(14),
				words = left + Pixels(10) + glyph + Pixels(6), wrap = std::max(Pixels(40), right - Pixels(8) - words);
	const float height = ImGui::CalcTextSize(text.c_str(), nullptr, false, wrap).y + Pixels(8);
	const ImVec2 at(left, ImGui::GetCursorScreenPos().y);
	const std::vector<ScriptPlaceInText> places = FindScriptPlaces(workspace.Edited.Assets(), text);
	const bool leads = !places.empty() && workspace.CanOpenScript(places.front().Script);
	ImGui::SetCursorScreenPos(at);
	const bool isPressed = ImGui::InvisibleButton(id, {right - left, height});
	NameItem(ImGui::GetItemID(), id);
	if (leads)
	{
		if (ImGui::IsItemHovered())
			list->AddRectFilled(at, {right, at.y + height}, s_Colors.Hover);
		Hint("Click to go to that line");
		if (isPressed)
			workspace.OpenScript(places.front().Script, places.front().Line);
	}
	const ImU32 color = isError ? s_Colors.Bad : s_Colors.Warning;
	DrawIcon(list, isError ? Icon::Error : Icon::Warning, {left + Pixels(10), at.y + Pixels(4)}, glyph, color);
	list->AddText(
		ImGui::GetFont(), ImGui::GetFontSize(), {words, at.y + Pixels(4)}, color, text.c_str(), nullptr, wrap);
}

// --- at entities ---

std::vector<ScriptRows::Listed> ScriptRows::Gather(
	const Workspace& workspace, const std::vector<Entity>& entities) const
{
	const World& world = workspace.Edited.Shown();
	std::vector<Listed> found;
	for (const ScriptUse& main : world.TryGet<Scripts>(entities.back())->List)
	{
		const AssetEntry* entry = workspace.Edited.Assets().Find(main.Script);
		Listed script{.Id = main.Script, .Name = entry ? entry->Name : "Missing"};
		for (const Entity entity : entities)
		{
			const std::vector<ScriptUse>& own = world.TryGet<Scripts>(entity)->List;
			const auto use = std::ranges::find(own, main.Script, &ScriptUse::Script);
			if (use == own.end())
				break;
			script.Owners.push_back(world.IdOf(entity));
			script.Uses.push_back(&*use);
		}
		if (script.Uses.size() == entities.size())
			found.push_back(std::move(script));
	}
	return found;
}

size_t ScriptRows::Draw(Workspace& workspace, const std::vector<Entity>& entities, const PropertySource& scripts,
	PropertyRows& rows, const PropertyRows::Filter& filter, bool isShown)
{
	size_t listed = 0;
	const bool isFiltered = !filter.Words.empty() || filter.HasOnlyChanged;
	const bool isAllFound = HasWords("Scripts", filter.Words);
	for (Listed& script : Gather(workspace, entities))
	{
		const ScriptUse* original = nullptr;
		if (scripts.Copy)
		{
			const std::vector<ScriptUse>& all = static_cast<const Scripts*>(scripts.Standard)->List;
			if (const auto found = std::ranges::find(all, script.Id, &ScriptUse::Script); found != all.end())
				original = &*found;
		}
		script.Copy = original ? scripts.Copy : nullptr;
		const ScriptForm form(workspace.Edited.Scripts().Read(script.Id).Values);
		std::vector<ScriptForm::Filled> filled;
		const ScriptForm::Filled standard = form.Fill(original);
		PropertySource source{.Name = std::format("{} {}", script.Name, script.Id.ToText()),
			.What = &form.Description(),
			.Standard = standard.get()};
		PrefabFields copy;
		if (script.Copy)
		{
			for (const Field& field : form.Description().Fields)
				if (script.Copy->Has(PathOf(script.Id, field.Name)))
					copy.Own.push_back(field.Name);
			copy.Run = [run = script.Copy->Run, id = script.Id](const char* command, const std::string& path)
			{ run(command, PathOf(id, path.substr(0, path.find_first_of(".[")))); };
			source.Copy = &copy;
		}
		for (const ScriptUse* use : script.Uses)
			source.Values.push_back(filled.emplace_back(form.Fill(use)).get());
		source.Set = [&workspace, owners = script.Owners, id = script.Id](const PropertyChange& change)
		{
			if (!change.Values.AsObject().empty())
			{
				Json arguments = OfScript(change.Thing ? std::vector{owners[*change.Thing]} : owners, id);
				arguments.Set("Values", change.Values);
				workspace.Run("Script.SetValues", arguments, {.MergeKey = workspace.DragKey()});
			}
			if (change.IsDone)
				workspace.EndDrag();
		};
		PropertyRows::Filter inner = filter;
		if (isAllFound)
			inner.Words.clear();
		const size_t count = rows.Draw(workspace, source, inner, false);
		if (isFiltered && count == 0 && (filter.HasOnlyChanged || !HasWords(script.Name, filter.Words)))
			continue;
		listed += count + 1;
		if (!isShown)
			continue;
		ImGui::PushID(script.Id.ToText().c_str());
		const size_t changed = PropertyRows::CountChanged(source);
		script.Remark = scripts.Copy && !original ? "not in the prefab"
						: changed                 ? std::format("{} changed", changed)
												  : "";
		DrawHead(workspace, script, rows, changed);
		if (!m_Folded.contains(script.Id))
		{
			DrawProblems(workspace, script);
			if (count > 0)
				rows.Draw(workspace, source, inner);
			else if (form.Values().empty() && workspace.Edited.Scripts().Read(script.Id).Problem.empty())
				DrawFaintLine("Has no Values that could be set here");
		}
		ImGui::PopID();
	}
	return listed;
}

void ScriptRows::DrawHead(Workspace& workspace, const Listed& script, PropertyRows& rows, size_t changed)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	ImDrawList* list = window->DrawList;
	const float height = Pixels(26), left = window->InnerRect.Min.x, right = window->InnerRect.Max.x,
				arrow = Pixels(10), wide = Pixels(26);
	const ImVec2 at(left, ImGui::GetCursorScreenPos().y);
	const bool isOpen = !m_Folded.contains(script.Id), canOpen = workspace.CanOpenScript(script.Id);
	const float middle = at.y + std::floor((height - FieldHeight()) / 2), buttons = canOpen ? 2 * wide : wide;
	bool wantsMenu = false;
	{
		const AlwaysEnabled scope;
		ImGui::SetCursorScreenPos(at);
		ImGui::SetNextItemAllowOverlap();
		if (ImGui::InvisibleButton("##script", {std::max(1.0f, right - left - buttons), height}))
		{
			if (isOpen)
				m_Folded.insert(script.Id);
			else
				m_Folded.erase(script.Id);
		}
		NameItem(ImGui::GetItemID(), std::format("script {}", script.Name).c_str());
		wantsMenu = ImGui::IsItemHovered() && ImGui::IsMouseReleased(1);
		if (const AssetEntry* entry = workspace.Edited.Assets().Find(script.Id))
			Hint(entry->Path);
		list->AddRectFilled(at, {right, at.y + height - 1},
			ImGui::IsItemHovered() ? s_Colors.Header : Mixed(s_Colors.Panel, s_Colors.Header, 0.55f));
		list->AddRectFilled({left, at.y + height - 1}, {right, at.y + height}, s_Colors.Line);
		DrawIcon(list, isOpen ? Icon::Down : Icon::Right, {left + Pixels(10), at.y + std::floor((height - arrow) / 2)},
			arrow, s_Colors.Dim);
	}
	const bool isOnAtMain = script.Uses.back()->IsOn;
	const bool isMixed =
		std::ranges::any_of(script.Uses, [&](const ScriptUse* use) { return use->IsOn != isOnAtMain; });
	bool isOn = isOnAtMain;
	ImGui::SetCursorScreenPos({left + Pixels(26), middle});
	if (CheckBox("##script is on", isOn, isMixed))
	{
		Json arguments = OfScript(script.Owners, script.Id);
		arguments.Set("IsOn", isOn);
		rows.Later([&workspace, arguments] { workspace.Run("Script.Switch", arguments); });
	}
	Hint("Off, it is not called at all");
	const float x = left + Pixels(50);
	const float beside = script.Remark.empty() ? 0 : TextWidth(script.Remark) + Pixels(10);
	const float end = right - buttons - Pixels(4);
	PushFace(Face::Strong);
	TextIn(list, {x, at.y}, {end - beside, at.y + height - 1}, script.Name,
		script.Name == "Missing" ? s_Colors.Bad
		: isOnAtMain             ? s_Colors.Bright
								 : s_Colors.Faint);
	PopFace();
	TextIn(list, {end - beside, at.y}, {end, at.y + height - 1}, script.Remark, s_Colors.Dim, 1);

	const AlwaysEnabled scope;
	if (canOpen)
	{
		ImGui::SetCursorScreenPos({right - buttons, middle});
		if (Button("##open script", Icon::Rename, {.Width = wide, .IconSize = 14, .IconColor = s_Colors.Dim},
				std::format("Open it in {}", NameOfScriptEditor(workspace.Settings()))))
			workspace.OpenScript(script.Id);
	}
	ImGui::SetCursorScreenPos({right - wide, middle});
	if (Button(
			"##script menu", Icon::Dots, {.Width = wide, .IconSize = 14, .IconColor = s_Colors.Dim}, "Order, remove") ||
		wantsMenu)
		ImGui::OpenPopup("script");
	DrawMenu(workspace, script, rows, changed);
	ImGui::SetCursorScreenPos(at);
	ImGui::Dummy({1, height});
}

void ScriptRows::DrawMenu(Workspace& workspace, const Listed& script, PropertyRows& rows, size_t changed)
{
	if (!BeginContextMenu("script"))
		return;
	const bool isEditing = workspace.IsEditing(), canOpen = workspace.CanOpenScript(script.Id);
	const auto run = [&](const char* command, Json arguments)
	{ rows.Later([&workspace, command, arguments = std::move(arguments)] { workspace.Run(command, arguments); }); };
	const auto move = [&](int by)
	{
		Json arguments = OfScript(script.Owners, script.Id);
		arguments.Set("By", by);
		run("Script.Reorder", std::move(arguments));
	};
	if (MenuItem(std::format("Open in {}", NameOfScriptEditor(workspace.Settings())).c_str(), Icon::Rename, nullptr,
			false, canOpen))
		workspace.OpenScript(script.Id);
	if (MenuItem("Show in the Content Browser", Icon::Browser, nullptr, false,
			workspace.Edited.Assets().Find(script.Id) != nullptr))
		workspace.ShowAsset(script.Id);
	ImGui::Separator();
	const std::vector<ScriptUse>& all =
		workspace.Edited.Shown().TryGet<Scripts>(workspace.Edited.Shown().Find(script.Owners.back()))->List;
	if (MenuItem("Call It Earlier", Icon::Up, nullptr, false, isEditing && &all.front() != script.Uses.back()))
		move(-1);
	if (MenuItem("Call It Later", Icon::Down, nullptr, false, isEditing && &all.back() != script.Uses.back()))
		move(1);
	if (script.Copy)
	{
		const std::string path = PathOf(script.Id);
		const auto choose = [&](const char* name, Icon icon, const char* command)
		{
			if (MenuItem(name, icon, nullptr, false, isEditing && script.Copy->Has(path)))
				rows.Later([take = script.Copy->Run, command, path] { take(command, path); });
		};
		choose("Back to the Prefab's", Icon::Reset, "Prefab.Revert");
		choose("Apply to the Prefab", Icon::Check, "Prefab.Apply");
	}
	else if (MenuItem("Back to the Script's Own Values", Icon::Reset, nullptr, false, isEditing && changed > 0))
	{
		Json values = Json::MakeObject();
		for (const ScriptUse* use : script.Uses)
			for (const ScriptValue& value : use->Values)
				values.Set(value.Name, Json());
		Json arguments = OfScript(script.Owners, script.Id);
		arguments.Set("Values", std::move(values));
		run("Script.SetValues", std::move(arguments));
	}
	ImGui::Separator();
	if (MenuItem("Remove", Icon::Trash, nullptr, false, isEditing))
		run("Script.Detach", OfScript(script.Owners, script.Id));
	EndPopupMenu();
}

void ScriptRows::DrawProblems(Workspace& workspace, const Listed& script)
{
	ScriptBook& book = workspace.Edited.Scripts();
	const bool isBroken = !book.Read(script.Id).Problem.empty();
	const std::vector<std::string> wrong = book.Check(Scripts{{*script.Uses.back()}});
	for (size_t i = 0; i < wrong.size(); i++)
		DrawScriptProblem(workspace, std::format("##script problem {}", i).c_str(), wrong[i], isBroken);
	const std::vector<std::string>& hints = book.Read(script.Id).Hints;
	for (size_t i = 0; i < hints.size(); i++)
		DrawScriptProblem(workspace, std::format("##script hint {}", i).c_str(), hints[i], false);
	const Simulation* game = workspace.Edited.Game();
	if (!game || isBroken)
		return;
	int number = 0; // Of several things each can have stopped at another place.
	for (const ScriptProblem& problem : game->Scripts().Problems())
		if (problem.Script == script.Id && problem.Entity)
		{
			ImGui::PushID(number++);
			DrawScriptProblem(
				workspace, "##script stopped", std::format("Stopped: {}", problem.What.What.Describe()), true);
			ImGui::PopID();
		}
}

void ScriptRows::DrawAdding(Workspace& workspace, const std::vector<Entity>& entities, PropertyRows& rows)
{
	const World& world = workspace.Edited.Shown();
	std::vector<EntityId> owners;
	for (const Entity entity : entities)
		owners.push_back(world.IdOf(entity));
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const float left = window->InnerRect.Min.x + Pixels(10), width = Pixels(120);
	const ImVec2 at(left, ImGui::GetCursorScreenPos().y + Pixels(5));
	ImGui::SetCursorScreenPos(at);
	const bool isPressed = Button(
		"Add Script", Icon::Plus, {.IsFlat = false, .Opens = true, .Width = width}, "One that says what it does");
	const auto attach = [&](AssetId script)
	{ rows.Later([&workspace, owners, script] { GiveScript(workspace, owners, script); }); };
	if (ImGui::BeginDragDropTarget())
	{
		const ImGuiPayload* payload = ImGui::GetDragDropPayload();
		const AssetEntry* dragged = payload && payload->IsDataType(s_AssetPayload)
										? workspace.Edited.Assets().Find(*static_cast<const AssetId*>(payload->Data))
										: nullptr;
		if (dragged && dragged->Kind == Script::s_AssetKind && ImGui::AcceptDragDropPayload(s_AssetPayload))
			attach(dragged->Id);
		ImGui::EndDragDropTarget();
	}
	const float wide = Pixels(270);
	if (BeginPicker("add script", isPressed, m_Words, wide))
	{
		if (ImGui::IsWindowAppearing())
			m_IsNaming = false;
		ImGui::BeginChild("scripts", {wide, Pixels(280)});
		// What is searched for and not there can be made, and is called that. Else it is asked for its name first,
		// because that is written into it.
		std::string name = m_Words;
		bool isDecided = false;
		if (m_IsNaming)
		{
			if (std::exchange(m_IsNamingNew, false))
				ImGui::SetKeyboardFocusHere();
			ImGui::SetNextItemWidth(wide);
			isDecided = ImGui::InputTextWithHint("##script name", "Its name", &m_NewName,
							ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll) &&
						m_NewName.find_first_not_of(' ') != std::string::npos;
			NameItem(ImGui::GetItemID(), "script name");
			name = m_NewName;
			if (ImGui::IsItemDeactivated() && ImGui::IsKeyPressed(ImGuiKey_Escape, false))
				m_IsNaming = false;
		}
		else if (ChoiceRow(m_Words.empty() ? "New Script...###new script"
										   : std::format("New: {}.lua###new script", name).c_str(),
					 Icon::CreateNew, false, "Makes a file in the folder Scripts"))
		{
			isDecided = !m_Words.empty();
			m_IsNaming = m_IsNamingNew = !isDecided;
			m_NewName = "New Script";
		}
		if (isDecided)
		{
			ImGui::CloseCurrentPopup();
			rows.Later(
				[&workspace, owners, name]
				{
					std::error_code code;
					std::string path = std::format("Scripts/{}.lua", name);
					for (int i = 2;
						std::filesystem::exists(workspace.Edited.ProjectFolder() / PathFromUtf8(path), code); i++)
						path = std::format("Scripts/{} {}.lua", name, i);
					const std::optional<Json> made = workspace.Run("Script.Create", Json::MakeObject({{"Path", path}}));
					if (made && workspace.Run("Script.Attach",
									Json::MakeObject({{"Entities", ToJson(owners)}, {"Script", path}})))
						workspace.Say(std::format("Made {}", path));
				});
		}
		for (const AssetEntry* entry : workspace.Edited.Assets().All())
		{
			if (entry->Kind != Script::s_AssetKind || !HasWords(entry->Name + " " + entry->Path, m_Words))
				continue;
			const bool isThere = std::ranges::all_of(entities,
				[&](Entity entity)
				{
					const std::vector<ScriptUse>& own = world.TryGet<Scripts>(entity)->List;
					return std::ranges::find(own, entry->Id, &ScriptUse::Script) != own.end();
				});
			if (!isThere && ChoiceRow(std::format("{}###{}", entry->Name, entry->Id.ToText()).c_str(),
								IconOfAsset(entry->Kind), false, entry->Path))
			{
				ImGui::CloseCurrentPopup();
				attach(entry->Id);
			}
		}
		ImGui::EndChild();
		EndPopupMenu();
	}
	ImGui::SetCursorScreenPos({window->InnerRect.Min.x, at.y + FieldHeight() + Pixels(6)});
	ImGui::Dummy({1, 0});
}

// --- a script by itself ---

void ScriptPanel::Draw(Workspace& workspace, const AssetEntry& entry, PropertyRows& rows)
{
	const AssetId id = entry.Id;
	const ImGuiWindow* outer = ImGui::GetCurrentWindow();
	const ScriptPage& page = workspace.Edited.Scripts().Read(id);
	if (m_Shown != id || m_Version != entry.Version)
	{
		m_Shown = id;
		m_Version = entry.Version;
		const Result<std::shared_ptr<const Script>> script = workspace.Edited.Assets().Load<Script>(id);
		m_Code.Set(script ? (*script)->Text : "");
	}
	if (workspace.CanOpenScript(id))
	{
		if (Button(std::format("Open in {}", NameOfScriptEditor(workspace.Settings())).c_str(), Icon::Rename,
				{.IsFlat = false}))
			workspace.OpenScript(id);
		ImGui::SameLine(0, Pixels(6));
		if (Button("Open With", Icon::None, {.IsFlat = false, .Opens = true}, "Which program scripts are opened in"))
			ImGui::OpenPopup("open with");
		if (BeginPopupMenu("open with", {ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y + Pixels(2)}))
		{
			OpenWithItems(workspace, id);
			EndPopupMenu();
		}
		ImGui::Dummy({1, Pixels(2)});
	}
	ImGui::SetCursorScreenPos({outer->InnerRect.Min.x, ImGui::GetCursorScreenPos().y});
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	ImGui::BeginChild("script", {0, 0}, 0, ImGuiWindowFlags_NoNavInputs);
	int wrongLine = 0;
	if (!page.Problem.empty())
	{
		const std::string text = page.Problem.front().Describe();
		DrawScriptProblem(workspace, "##script problem", text, true);
		for (const ScriptPlaceInText& place : FindScriptPlaces(workspace.Edited.Assets(), text))
			if (place.Script == id && !wrongLine)
				wrongLine = place.Line;
	}
	for (size_t i = 0; i < page.Hints.size(); i++)
		DrawScriptProblem(workspace, std::format("##script hint {}", i).c_str(), page.Hints[i], false);

	std::string calls;
	for (const std::string& name : page.Callbacks)
		calls += (calls.empty() ? "" : ", ") + name;
	Section("Values", m_HasValues, Icon::Details, page.Values.empty() ? "none" : std::to_string(page.Values.size()));
	if (m_HasValues && !page.Values.empty())
	{
		const ScriptForm form(page.Values);
		const ScriptForm::Filled standard = form.Fill(nullptr);
		ImGui::BeginDisabled(); // They are what the text says, and are changed there.
		rows.Draw(workspace,
			{.Name = "script " + id.ToText(),
				.What = &form.Description(),
				.Values = {standard.get()},
				.Standard = standard.get(),
				.Set = [](const PropertyChange&) {}},
			{});
		ImGui::EndDisabled();
	}
	Section("Text", m_HasText, Icon::Text);
	if (m_HasText && !calls.empty())
		DrawFaintLine(("The engine calls " + calls).c_str());
	if (m_HasText)
		m_Code.Draw("text", {0, std::max(Pixels(160), ImGui::GetContentRegionAvail().y)},
			{.Remark = "--",
				.ColorOf = [&](size_t line) -> ImU32
				{ return wrongLine && line + 1 == static_cast<size_t>(wrongLine) ? Fade(s_Colors.Bad, 0.22f) : 0; }});
	ImGui::EndChild();
	ImGui::PopStyleVar();
}

} // namespace Engine::Editor::Ui
