#include "Editor/Window/ComponentSections.h"

#include "Editor/Window/CreateMenu.h"
#include "Editor/Window/Widgets.h"
#include "Engine/Animation/AnimationPlayer.h"
#include "Engine/Audio/AudioComponents.h"
#include "Engine/Particles/ParticleSource.h"
#include "Engine/Script/Script.h"

#include <algorithm>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

// "example.terrain/Brush" is a Brush.
std::string NameOfComponent(std::string_view name)
{
	return WordsOf(name.substr(name.rfind('/') + 1));
}

} // namespace

bool ComponentSections::BeginSection(
	const std::string& name, const std::string& heading, Icon icon, const std::string& remark, bool hasMenu)
{
	bool isOpen = !m_Folded.contains(name);
	Section(std::format("{}###section {}", heading, name).c_str(), isOpen, icon, remark, hasMenu ? Pixels(30) : 0);
	if (isOpen)
		m_Folded.erase(name);
	else
		m_Folded.insert(name);
	return isOpen;
}

// The joints that all of these entities could hang on.
static TextChoices JointsFor(Session& session, const std::vector<Entity>& entities)
{
	const World& world = session.Shown();
	TextChoices out{.WhyMissing = "The skeleton of its Animator has no joint of this name"};
	std::vector<AssetId> seen;
	for (const Entity entity : entities)
	{
		const Entity animated = session.Animations().AnimatorOf(world, entity);
		if (animated == Entity::None)
			return {.WhyNone = world.TryGet<JointAttachment>(entity)->Target
								   ? "It cannot hang on its Target. Choose another one that has an Animator"
								   : "Nothing above it has an Animator. Choose one as its Target"};
		const AssetId id = world.TryGet<Animator>(animated)->Skeleton;
		if (std::ranges::find(seen, id) != seen.end())
			continue;
		const auto skeleton = id ? session.Assets().Load<Skeleton>(id) : Error{""};
		if (!skeleton)
			return {.WhyNone =
						std::format("The Animator of \"{}\" has no Skeleton that can be read", world.NameOf(animated))};
		if (seen.empty())
			for (const SkeletonJoint& joint : (*skeleton)->Joints)
				out.Names.push_back(joint.Name);
		else
			std::erase_if(out.Names, [&](const std::string& name) { return (*skeleton)->Find(name) < 0; });
		seen.push_back(id);
	}
	out.WhyNone = "Their Animators have no joint in common";
	return out;
}

size_t ComponentSections::Draw(Workspace& workspace, const std::vector<Entity>& entities, const ComponentType& type,
	const PropertyRows::Filter& filter, const std::string& heading, const PrefabPart* part,
	std::span<const std::string_view> without)
{
	const World& world = workspace.Edited.Shown();
	const AnyValue standard(type.Description);
	std::vector<EntityId> ids;
	PropertySource source{.Name = type.Name, .What = &type.Description, .Standard = standard.Data()};
	for (const Entity entity : entities)
	{
		ids.push_back(world.IdOf(entity));
		source.Values.push_back(world.TryGet(entity, type));
	}
	const void* const original = part ? part->Content->Entities->TryGet(part->Original, type) : nullptr;
	const bool isNew = part && (!original || part->Own.Added.contains(type.Name));
	PrefabFields copy;
	if (original && !isNew)
	{
		if (const auto own = part->Own.Changed.find(type.Name); own != part->Own.Changed.end())
			for (const Json::Member& field : own->second.Fields.AsObject())
				copy.Own.push_back(field.Name);
		copy.Run = [&workspace, id = part->Id.ToText(), name = type.Name](const char* command, const std::string& path)
		{ workspace.Run(command, Json::MakeObject({{"Entity", id}, {"Component", name}, {"Field", path}})); };
		source.Standard = original;
		source.Copy = &copy;
	}
	source.Set = [&workspace, ids, name = type.Name](const PropertyChange& change)
	{
		if (!change.Values.AsObject().empty())
			workspace.Run("Component.Set",
				Json::MakeObject({{"Entities", ToJson(change.Thing ? std::vector{ids[*change.Thing]} : ids)},
					{"Component", name}, {"Values", change.Values}}),
				{.MergeKey = workspace.DragKey()});
		if (change.IsDone)
			workspace.EndDrag();
	};
	const bool isFiltered = !filter.Words.empty() || filter.HasOnlyChanged;
	const bool isScripts = type.Name == TypeOf<Scripts>().Name;
	ParameterRows* const parameters = type.Name == TypeOf<Animator>().Name ? &m_OfGraph
									  : type.Name == TypeOf<ParticleSource>().Name
										  ? static_cast<ParameterRows*>(&m_OfEffect)
										  : nullptr;
	if (parameters)
		source.Without = {"Parameters"};
	if (type.Name == TypeOf<JointAttachment>().Name)
		source.Choices["Joint"] = JointsFor(workspace.Edited, entities);
	const bool isAnyChanged = PropertyRows::CountChanged(source) > 0; // The menu is about all of it.
	source.Without.insert(source.Without.end(), without.begin(), without.end());
	size_t listed = isScripts ? m_Scripts.Draw(workspace, entities, source, m_Rows, filter, false)
							  : m_Rows.Draw(workspace, source, filter, false);
	if (parameters)
		listed += parameters->Draw(workspace, ids, source, m_Rows, filter, false);
	if ((isFiltered || !without.empty()) && listed == 0)
		return 0;
	const size_t changed =
		PropertyRows::CountChanged(source) + (parameters ? parameters->CountChanged(workspace, source) : 0);
	ImGui::PushID(type.Name.c_str());
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float right = at.x + ImGui::GetContentRegionAvail().x;
	// What scripts have by themselves is measured by the scripts, which say it in their own rows.
	const std::string remark = isNew          ? "not in the prefab"
							   : changed == 0 ? ""
							   : !isScripts   ? std::format("{} changed", changed)
							   : source.Copy  ? "not as in the prefab"
											  : "";
	const bool isOpen = BeginSection(
		type.Name, heading.empty() ? NameOfComponent(type.Name) : heading, IconOfComponent(type.Name), remark, true);
	const bool wantsMenu = ImGui::IsItemHovered() && ImGui::IsMouseReleased(1);
	Hint(type.Description.Note);
	const ImVec2 below = ImGui::GetCursorScreenPos();
	ImGui::SetCursorScreenPos({right - Pixels(28), at.y + Pixels(1)});
	if (Button("##menu", Icon::Dots, {.Width = Pixels(26), .IconSize = 14, .IconColor = s_Colors.Dim},
			"Copy, paste, remove") ||
		wantsMenu)
		ImGui::OpenPopup("component");
	DrawMenu(workspace, ids, type, source, isAnyChanged || changed > 0, isNew);
	ImGui::SetCursorScreenPos(below);
	ImGui::PopID();
	if (isOpen && !isFiltered && type.Name == TypeOf<SoundSource>().Name)
		if (const AssetId sound = static_cast<const SoundSource*>(source.Values.back())->Sound)
			m_SoundPlayer.Draw(workspace, sound);
	if (isOpen && isScripts)
	{
		m_Scripts.Draw(workspace, entities, source, m_Rows, filter);
		if (!isFiltered)
			m_Scripts.DrawAdding(workspace, entities, m_Rows);
	}
	else if (isOpen)
	{
		m_Rows.Draw(workspace, source, filter);
		if (parameters)
			parameters->Draw(workspace, ids, source, m_Rows, filter);
	}
	return std::max<size_t>(listed, 1);
}

void ComponentSections::DrawMenu(Workspace& workspace, const std::vector<EntityId>& ids, const ComponentType& type,
	const PropertySource& source, bool isChanged, bool isNew)
{
	if (!BeginContextMenu("component"))
		return;
	const bool isEditing = workspace.IsEditing();
	const auto set = [&](Json fields)
	{
		m_Rows.Later(
			[&workspace, ids, name = type.Name, fields = std::move(fields)]
			{
				workspace.Run("Component.Set",
					Json::MakeObject({{"Entities", ToJson(ids)}, {"Component", name}, {"Values", fields}}));
			});
	};
	if (MenuItem("Copy", Icon::Copy))
		ImGui::SetClipboardText(WriteJson(
			Json::MakeObject({{type.Name, ToJson(type.Description, source.Values.back())}}), JsonStyle::Pretty)
				.c_str());
	// Only what was copied from one of the same kind.
	const char* text = ImGui::GetClipboardText();
	const Result<Json> copied = ReadJson(text ? text : "");
	const Json* fields = copied ? copied->Find(type.Name) : nullptr;
	if (MenuItem("Paste", Icon::Paste, nullptr, false, isEditing && fields && fields->IsObject()))
		set(*fields);
	if (source.Copy)
	{
		if (MenuItem("Back to the Prefab's", Icon::Reset, nullptr, false, isEditing && isChanged))
			m_Rows.Later([run = source.Copy->Run] { run("Prefab.Revert", ""); });
	}
	else if (MenuItem("Back to the Standard", Icon::Reset, nullptr, false, isEditing && isChanged))
		set(ToJson(type.Description, source.Standard));
	if ((source.Copy || isNew) &&
		MenuItem("Apply to the Prefab", Icon::Check, nullptr, false, isEditing && (isChanged || isNew)))
		m_Rows.Later([&workspace, id = ids.back().ToText(), name = type.Name]
			{ workspace.Run("Prefab.Apply", Json::MakeObject({{"Entity", id}, {"Component", name}})); });
	ImGui::Separator();
	if (MenuItem("Remove", Icon::Trash, nullptr, false, isEditing))
		m_Rows.Later([&workspace, ids, name = type.Name]
			{ workspace.Run("Component.Remove", Json::MakeObject({{"Entities", ToJson(ids)}, {"Component", name}})); });
	EndPopupMenu();
}

void ComponentSections::DrawRemoved(Workspace& workspace, const PrefabPart& part, const std::string& component)
{
	ImGui::PushID(component.c_str());
	if (BeginSection(
			"removed " + component, NameOfComponent(component), IconOfComponent(component), "removed here", false))
	{
		const auto button = [&](const char* name, Icon icon, const char* note, const char* command)
		{
			if (Button(name, icon, {.IsEnabled = workspace.IsEditing(), .IsFlat = false}, note))
				m_Rows.Later([&workspace, command, id = part.Id.ToText(), component]
					{ workspace.Run(command, Json::MakeObject({{"Entity", id}, {"Component", component}})); });
		};
		ImGui::Dummy({1, Pixels(6)});
		ImGui::SetCursorPosX(Pixels(10));
		button("Put It Back", Icon::Reset, "As the prefab has it", "Prefab.Revert");
		ImGui::SameLine(0, Pixels(6));
		button("Remove from the Prefab", Icon::Trash, "And so from all of its copies", "Prefab.Apply");
		ImGui::Dummy({1, Pixels(6)});
	}
	ImGui::PopID();
}

void ComponentSections::DrawKept(Workspace& workspace, Entity entity, const KeptComponent& kept)
{
	ImGui::PushID(kept.Name.c_str());
	if (BeginSection("kept " + kept.Name, NameOfComponent(kept.Name), Icon::Warning, "not understood", false))
	{
		ImGui::SetCursorPosX(Pixels(10));
		ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - Pixels(10));
		ImGui::Dummy({1, Pixels(4)});
		ImGui::SetCursorPosX(Pixels(10));
		ImGui::TextWrapped("%s. It does nothing, and is saved again as it was.", kept.Reason.c_str());
		ImGui::PopTextWrapPos();
		ImGui::Dummy({1, Pixels(4)});
		ImGui::SetCursorPosX(Pixels(10));
		if (Button("Remove", Icon::Trash, {.IsEnabled = workspace.IsEditing(), .IsFlat = false}))
			m_Rows.Later(
				[&workspace, name = kept.Name, id = workspace.Edited.Shown().IdOf(entity)]
				{
					workspace.Run("Component.Remove",
						Json::MakeObject({{"Entities", Json::MakeArray({id.ToText()})}, {"Component", name}}));
				});
		ImGui::Dummy({1, Pixels(6)});
	}
	ImGui::PopID();
}

// --- adding ---

void ComponentMenu::Open()
{
	m_IsAsked = true;
	m_Words.clear();
	m_Row = 0;
}

void ComponentMenu::Draw(Workspace& workspace, const std::vector<EntityId>& entities, ImVec2 at)
{
	if (std::exchange(m_IsAsked, false))
		ImGui::OpenPopup("add component");
	if (!BeginPopupMenu("add component", at))
		return;
	const World& world = workspace.Edited.Shown();
	const float width = Pixels(270);
	if (ImGui::IsWindowAppearing() || (!ImGui::IsAnyItemActive() && !ImGui::IsMouseDown(0)))
		ImGui::SetKeyboardFocusHere();
	if (SearchField("component search", "Search...", m_Words, width))
		m_Row = 0;
	struct Choice
	{
		std::string Label;
		Icon Look = Icon::None;
		std::string Note;
		const ComponentType* Component = nullptr; // Null: it is a script.
		AssetId Script;
		int Rank = 0;
	};
	// What is called exactly that, then what has the words in its name, then what is found by its note or its folder.
	const auto rankOf = [&](const std::string& name, const std::string& otherName)
	{
		const auto isExactly = [&](const std::string& text)
		{ return text.size() == m_Words.size() && HasWords(text, m_Words); };
		return isExactly(name) || isExactly(otherName) ? 0 : HasWords(name + " " + otherName, m_Words) ? 1 : 2;
	};
	// Those that not all of them have.
	std::vector<Choice> found;
	for (const ComponentType* type : world.Registry().All())
		if (HasWords(
				std::format("{} {} {}", NameOfComponent(type->Name), type->Name, type->Description.Note), m_Words) &&
			!std::ranges::all_of(entities, [&](EntityId id) { return world.TryGet(world.Find(id), *type) != nullptr; }))
			found.push_back({.Label = std::format("{}###{}", NameOfComponent(type->Name), type->Name),
				.Look = IconOfComponent(type->Name),
				.Note = type->Description.Note,
				.Component = type,
				.Rank = rankOf(NameOfComponent(type->Name), type->Name)});
	const auto hasScript = [&](EntityId id, AssetId script)
	{
		const Scripts* own = world.TryGet<Scripts>(world.Find(id));
		return own && std::ranges::find(own->List, script, &ScriptUse::Script) != own->List.end();
	};
	for (const AssetEntry* entry : workspace.Edited.Assets().All())
		if (entry->Kind == Script::s_AssetKind && HasWords(entry->Name + " " + entry->Path, m_Words) &&
			!std::ranges::all_of(entities, [&](EntityId id) { return hasScript(id, entry->Id); }))
			found.push_back({.Label = std::format("{}###{}", entry->Name, entry->Id.ToText()),
				.Look = IconOfAsset(entry->Kind),
				.Note = entry->Path,
				.Script = entry->Id,
				.Rank = rankOf(entry->Name, entry->Name)});
	std::ranges::stable_sort(found, {}, &Choice::Rank);
	const int count = static_cast<int>(found.size());
	const Choice* chosen = nullptr;
	if (count > 0 && !m_Words.empty())
	{
		const int by = int(ImGui::IsKeyPressed(ImGuiKey_DownArrow)) - int(ImGui::IsKeyPressed(ImGuiKey_UpArrow));
		m_Row = (std::min(m_Row, count - 1) + by + count) % count;
		if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))
			chosen = &found[static_cast<size_t>(m_Row)];
	}
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, Pixels(1)));
	ImGui::BeginChild("kinds", {width, Pixels(340)});
	for (int i = 0; i < count; i++)
	{
		const Choice& choice = found[static_cast<size_t>(i)];
		if (ChoiceRow(choice.Label.c_str(), choice.Look, !m_Words.empty() && i == m_Row, choice.Note))
			chosen = &choice;
	}
	if (count == 0)
		ImGui::TextDisabled("Nothing is called that");
	ImGui::EndChild();
	ImGui::PopStyleVar();
	if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		ImGui::CloseCurrentPopup();
	if (chosen)
	{
		ImGui::CloseCurrentPopup();
		if (chosen->Script)
			GiveScript(workspace, entities, chosen->Script);
		else
		{
			// Only to those that have none yet.
			std::vector<EntityId> to;
			for (const EntityId id : entities)
				if (!world.TryGet(world.Find(id), *chosen->Component))
					to.push_back(id);
			workspace.Run(
				"Component.Add", Json::MakeObject({{"Entities", ToJson(to)}, {"Component", chosen->Component->Name}}));
		}
	}
	EndPopupMenu();
}

} // namespace Engine::Editor::Ui
