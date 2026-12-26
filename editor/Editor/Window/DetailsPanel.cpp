#include "Editor/Window/DetailsPanel.h"

#include "Editor/Window/CreateMenu.h"
#include "Editor/Window/Widgets.h"
#include "Engine/Audio/Sound.h"
#include "Engine/Particles/ParticleProgram.h"
#include "Engine/Script/Script.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

void DetailsPanel::Update(Workspace& workspace)
{
	m_Interface.Update();
	// Selected by whatever way: in the viewport, by going back a step or from outside.
	std::vector<EntityId> selected = workspace.Selected();
	if (selected == m_Selected)
		return;
	m_Selected = std::move(selected);
	if (!m_Selected.empty())
		workspace.IsAssetInDetails = false;
}

void DetailsPanel::Draw(Workspace& workspace)
{
	const AssetEntry* asset = workspace.IsAssetInDetails && !workspace.SelectedAssets.empty()
								  ? workspace.Edited.Assets().Find(workspace.SelectedAssets.back())
								  : nullptr;
	if (asset)
		DrawAsset(workspace, *asset);
	else if (workspace.Selected().empty() && workspace.InUse != PanelId::Viewport && IsSeen(PanelId::GameInterface) &&
			 workspace.Edited.Shown().HasAny<Engine::Canvas>())
	{
		const float edge = Pixels(10);
		ImGui::SetCursorPos({edge, ImGui::GetCursorPosY() + Pixels(6)});
		ImGui::BeginGroup();
		InterfaceDetails::DrawKeys(ImGui::GetContentRegionAvail().x - edge);
		ImGui::EndGroup();
	}
	else if (workspace.Selected().empty())
		EmptyNote(Icon::Details, "Nothing is selected", "Click something in the viewport or the Outliner");
	else
		DrawEntities(workspace);
	m_Sections.CarryOut();
}

void DetailsPanel::DrawFilter(float reservedAtRight)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const float left = window->InnerRect.Min.x + Pixels(8), right = window->InnerRect.Max.x - Pixels(8),
				mark = Pixels(28);
	const ImVec2 at(left, ImGui::GetCursorScreenPos().y);
	SearchField("search properties", "Search...", m_Filter.Words, right - left - mark - Pixels(4) - reservedAtRight);
	ImGui::SetCursorScreenPos({right - mark - reservedAtRight, at.y});
	if (Button(
			"##changed only", Icon::Filter, {.IsOn = m_Filter.HasOnlyChanged, .Width = mark}, "Only what was changed"))
		m_Filter.HasOnlyChanged = !m_Filter.HasOnlyChanged;
}

void DetailsPanel::DrawEntities(Workspace& workspace)
{
	const World& world = workspace.Edited.Shown();
	const std::vector<EntityId> selected = workspace.Selected();
	std::vector<Entity> entities;
	for (const EntityId id : selected)
		entities.push_back(world.Find(id));
	const Entity main = entities.back();
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	ImDrawList* list = window->DrawList;
	const float left = window->InnerRect.Min.x + Pixels(8), right = window->InnerRect.Max.x - Pixels(8),
				glyph = Pixels(18);

	// What it is.
	ImVec2 at(left, ImGui::GetCursorScreenPos().y + Pixels(7));
	const bool isOne = entities.size() == 1, isEditing = workspace.IsEditing();
	DrawIcon(list, isOne ? IconOfEntity(world, main) : Icon::Layers,
		{at.x, at.y + std::floor((FieldHeight() - glyph) / 2)}, glyph, s_Colors.Bright);
	const std::string kind = isOne ? KindOfEntity(world, main) : "";
	const float beside = isOne ? std::min(Pixels(130), TextWidth(kind)) + Pixels(10) : 0;
	ImGui::SetCursorScreenPos({at.x + glyph + Pixels(8), at.y});
	if (isOne)
	{
		ImGui::BeginDisabled(!isEditing);
		std::string name = world.NameOf(main);
		if (TextField("##name", name, right - beside - at.x - glyph - Pixels(8)))
			m_Sections.Rows().Later([&workspace, id = selected.back(), name]
				{ workspace.Run("Entity.Rename", Json::MakeObject({{"Entity", id.ToText()}, {"Name", name}})); });
		ImGui::EndDisabled();
		TextIn(list, {right - beside + Pixels(10), at.y}, {right, at.y + FieldHeight()}, kind, s_Colors.Dim, 1);
	}
	else
	{
		PushFace(Face::Strong);
		TextIn(list, {at.x + glyph + Pixels(8), at.y}, {right, at.y + FieldHeight()},
			std::format("{} items", entities.size()), s_Colors.Bright);
		PopFace();
	}
	at.y += FieldHeight() + Pixels(6);
	ImGui::SetCursorScreenPos(at);
	const bool isInCopy = isOne && m_Prefab.Draw(workspace, main, m_Sections.Rows());
	const PrefabPart* const part = isInCopy ? m_Prefab.Part() : nullptr;
	if (isInCopy)
		at.y += FieldHeight() + Pixels(6);
	ImGui::SetCursorScreenPos(at);
	const float add = Pixels(66);
	DrawFilter(add + Pixels(4));
	ImGui::SetCursorScreenPos({right - add, at.y});
	if (Button("Add", Icon::Plus, {.IsEnabled = isEditing, .IsFlat = false, .Width = add},
			"Give it another component or a script"))
		m_Adding.Open();
	m_Adding.Draw(workspace, selected, {right - Pixels(282), at.y + FieldHeight() + Pixels(2)});
	ImGui::SetCursorScreenPos({window->InnerRect.Min.x, at.y + FieldHeight() + Pixels(6)});

	// The game has a world of its own, which ends with it, so nothing in it is to be changed by mistake.
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	ImGui::BeginChild("rows", {0, 0}, 0, ImGuiWindowFlags_NoNavInputs);
	ImGui::BeginDisabled(!isEditing);
	const bool isDesigned =
		m_Filter.Words.empty() && !m_Filter.HasOnlyChanged && m_Interface.Knows(selected); // Else all of it is listed.
	if (isDesigned)
		m_Interface.Draw(ImGui::GetContentRegionAvail().x);
	// A folder that was just taken apart is gone.
	if (std::ranges::all_of(entities, [&](Entity entity) { return world.IsAlive(entity); }))
		DrawComponents(workspace, entities, part, isDesigned);
	ImGui::EndDisabled();
	ImGui::EndChild();
	ImGui::PopStyleVar();
	AcceptScripts(workspace, selected);
}

// `isDesigned`: only what the design above has not.
void DetailsPanel::DrawComponents(
	Workspace& workspace, const std::vector<Entity>& entities, const PrefabPart* part, bool isDesigned)
{
	const World& world = workspace.Edited.Shown();
	const Entity main = entities.back();
	const bool isOne = entities.size() == 1;
	const float top = ImGui::GetCursorScreenPos().y;
	size_t shown = 0, others = 0;
	const auto draw = [&](const ComponentType& type)
	{
		const std::span<const std::string_view> without =
			isDesigned ? m_Interface.Drawn(type.Name) : std::span<const std::string_view>();
		const size_t having = static_cast<size_t>(
			std::ranges::count_if(entities, [&](Entity entity) { return world.TryGet(entity, type) != nullptr; }));
		if (having == entities.size())
			shown += m_Sections.Draw(workspace, entities, type, m_Filter, {}, part, without);
		else
			others += having > 0 && without.empty();
	};
	// Where it is always comes first.
	const ComponentType* place = world.Registry().Find("Transform");
	if (place)
		draw(*place);
	for (const ComponentType* type : world.Registry().All())
		if (type != place)
			draw(*type);
	if (isOne)
		for (const KeptComponent& kept : world.KeptOf(main))
			m_Sections.DrawKept(workspace, main, kept);
	if (part && m_Filter.Words.empty())
		for (const std::string& component : part->Own.Removed)
			m_Sections.DrawRemoved(workspace, *part, component);
	const bool isFiltered = !m_Filter.Words.empty() || m_Filter.HasOnlyChanged;
	if (others > 0 && !isFiltered)
	{
		ImGui::SetCursorPos({Pixels(10), ImGui::GetCursorPosY() + Pixels(8)});
		ImGui::TextDisabled(
			"%s", std::format("{} {} not all of them have", others, others == 1 ? "component that" : "components that")
					  .c_str());
	}
	if (shown == 0 && !isDesigned && (!isOne || world.KeptOf(main).empty()))
	{
		if (isFiltered)
			EmptyNote(Icon::Search, m_Filter.Words.empty() ? "Nothing was changed" : "No property is called that");
		else if (others == 0)
			EmptyNote(Icon::Details, "It has no components yet", "\"Add\" gives it some");
	}
	ImGui::Dummy({1, Pixels(12)});
	if (shown) // Last, because it leaves the cursor elsewhere.
		DragNamesWidth(workspace.Settings().NamesWidth, top);
}

// Anywhere in the panel. A field that takes a script itself is smaller, and goes before.
void DetailsPanel::AcceptScripts(Workspace& workspace, const std::vector<EntityId>& entities)
{
	const ImGuiPayload* payload = ImGui::GetDragDropPayload();
	if (!payload || !payload->IsDataType(s_AssetPayload) || !workspace.IsEditing())
		return;
	const auto isScript = [&](AssetId asset)
	{
		const AssetEntry* entry = workspace.Edited.Assets().Find(asset);
		return entry && entry->Kind == Script::s_AssetKind;
	};
	const AssetId held = *static_cast<const AssetId*>(payload->Data);
	if (!isScript(held) || !ImGui::BeginDragDropTargetCustom(
							   ImGui::GetCurrentWindow()->InnerRect, ImGui::GetID("scripts for what is selected")))
		return;
	if (ImGui::AcceptDragDropPayload(s_AssetPayload))
	{
		std::vector<AssetId> scripts = workspace.DraggedAssets;
		if (std::ranges::find(scripts, held) == scripts.end()) // It comes from another panel.
			scripts = {held};
		std::erase_if(scripts, [&](AssetId asset) { return !isScript(asset); });
		m_Sections.Rows().Later(
			[&workspace, entities, scripts]
			{
				for (const AssetId script : scripts)
					GiveScript(workspace, entities, script);
			});
	}
	ImGui::EndDragDropTarget();
}

void DetailsPanel::DrawAsset(Workspace& workspace, const AssetEntry& entry)
{
	AssetDatabase& assets = workspace.Edited.Assets();
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	ImDrawList* list = window->DrawList;
	const float left = window->InnerRect.Min.x + Pixels(8), right = window->InnerRect.Max.x - Pixels(8),
				glyph = Pixels(18);
	ImVec2 at(left, ImGui::GetCursorScreenPos().y + Pixels(7));
	DrawIcon(
		list, IconOfAsset(entry.Kind), {at.x, at.y + std::floor((FieldHeight() - glyph) / 2)}, glyph, s_Colors.Bright);
	const std::string kind = WordsOf(entry.Kind);
	const float beside = TextWidth(kind) + Pixels(10);
	PushFace(Face::Strong);
	TextIn(list, {at.x + glyph + Pixels(8), at.y}, {right - beside, at.y + FieldHeight()}, entry.Name, s_Colors.Bright);
	PopFace();
	TextIn(list, {right - beside, at.y}, {right, at.y + FieldHeight()}, kind, s_Colors.Dim, 1);
	at.y += FieldHeight() + Pixels(2);
	TextIn(list, {at.x, at.y}, {right, at.y + FieldHeight()},
		entry.Path.empty()       ? "The engine brings it"
		: entry.Provider.empty() ? entry.Path
								 : std::format("{} ({})", entry.Path, entry.Provider),
		s_Colors.Dim);
	at.y += FieldHeight() + Pixels(4);
	if (entry.Kind == Sound::s_AssetKind && entry.Problem.empty())
	{
		ImGui::SetCursorScreenPos({window->InnerRect.Min.x, at.y - Pixels(4)});
		m_SoundPlayer.Draw(workspace, entry.Id);
		at.y = ImGui::GetCursorScreenPos().y + Pixels(4);
	}
	ImGui::SetCursorScreenPos(at);
	if (entry.Kind == Script::s_AssetKind && entry.Problem.empty())
	{
		m_Script.Draw(workspace, entry, m_Sections.Rows());
		return;
	}
	if (entry.Kind == ParticleEffect::s_AssetKind && entry.Problem.empty())
	{
		DrawEffect(workspace, entry);
		return;
	}
	if (entry.Kind == Prefab::s_AssetKind)
	{
		DrawPrefab(workspace, entry, m_Sections.Rows());
		return;
	}

	const Type* type = assets.EditableTypeOf(entry.Id);
	if (type && (m_Asset != entry.Id || (m_AssetRevision != assets.Revision() && m_AssetChanges.AsObject().empty())))
	{
		m_Asset = entry.Id;
		m_AssetRevision = assets.Revision();
		m_AssetProblem.clear();
		m_AssetValues.reset();
		m_AssetChanges = Json::MakeObject();
		if (Result<AnyValue> values = assets.ReadValues(entry.Id))
			m_AssetValues.emplace(values.Take());
		else
			m_AssetProblem = values.GetError().Describe();
	}
	const std::string problem = !entry.Problem.empty() ? entry.Problem : type ? m_AssetProblem : "";
	if (!problem.empty())
	{
		ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - Pixels(10));
		ImGui::PushStyleColor(ImGuiCol_Text, s_Colors.Warning);
		ImGui::TextUnformatted(problem.c_str());
		ImGui::PopStyleColor();
		ImGui::PopTextWrapPos();
	}
	if (!type || !m_AssetValues || &m_AssetValues->GetType() != type)
	{
		if (problem.empty())
			EmptyNote(IconOfAsset(entry.Kind), "Nothing can be set here",
				entry.Whole ? "It is a part of a file; what belongs to the file is set there" : nullptr);
		return;
	}
	DrawFilter(0);
	ImGui::SetCursorScreenPos({window->InnerRect.Min.x, at.y + FieldHeight() + Pixels(6)});

	// Kinds that are made here are shown as they change. How a file is imported counts when the mouse lets go, because
	// reading it anew takes its time.
	const AssetImporter* importer = assets.ImporterFor(entry.Path);
	const bool isLive = importer && importer->Content;
	const AnyValue standard(*type);
	const PropertySource source{.Name = entry.Kind,
		.What = type,
		.Values = {m_AssetValues->Data()},
		.Standard = standard.Data(),
		.Set = [this, &workspace, type, isLive, id = entry.Id](const PropertyChange& change)
		{
			for (const Json::Member& member : change.Values.AsObject())
				m_AssetChanges.Set(member.Name, member.Value);
			if (!change.Values.AsObject().empty() && m_AssetValues)
				if (const Result<void> good =
						SetFields(*type, m_AssetValues->Data(), change.Values, "Asset.Set.Values");
					!good)
				{
					workspace.Say(good.GetError().Describe(), LogLevel::Warning);
					m_AssetChanges = Json::MakeObject();
				}
			if ((isLive || change.IsDone) && !m_AssetChanges.AsObject().empty())
			{
				workspace.Run("Asset.Set",
					Json::MakeObject(
						{{"Asset", id.ToText()}, {"Values", std::exchange(m_AssetChanges, Json::MakeObject())}}),
					{.MergeKey = workspace.DragKey()});
				if (change.IsDone)
					m_Asset = {}; // As it is in the file now, whatever came of it.
			}
			if (change.IsDone)
				workspace.EndDrag();
		}};
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	ImGui::BeginChild("rows", {0, 0}, 0, ImGuiWindowFlags_NoNavInputs);
	ImGui::BeginDisabled(!workspace.IsEditing());
	const size_t changed = PropertyRows::CountChanged(source);
	size_t listed = 0;
	if (m_Sections.BeginSection("asset " + entry.Kind, isLive ? kind : "Import", IconOfAsset(entry.Kind),
			changed ? std::format("{} changed", changed) : "", false))
		listed = m_Sections.Rows().Draw(workspace, source, m_Filter);
	ImGui::EndDisabled();
	ImGui::Dummy({1, Pixels(12)});
	if (listed)
		DragNamesWidth(workspace.Settings().NamesWidth);
	ImGui::EndChild();
	ImGui::PopStyleVar();
}

void DetailsPanel::DrawEffect(Workspace& workspace, const AssetEntry& entry)
{
	const Result<std::shared_ptr<const ParticleEffect>> effect =
		workspace.Edited.Assets().Load<ParticleEffect>(entry.Id);
	if (!effect)
	{
		EmptyNote(Icon::Warning, "The effect cannot be read", effect.GetError().Describe().c_str());
		return;
	}
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const float left = window->InnerRect.Min.x + Pixels(8), width = window->InnerRect.GetWidth() - Pixels(16),
				names = std::min(TextWidth("Parameters") + Pixels(14), width / 2);
	float y = ImGui::GetCursorScreenPos().y;
	ImGui::SetCursorScreenPos({left, y});
	if (Button("Edit in VFX", Icon::Effect, {.IsFlat = false, .Width = width},
			"Its emitters and what they do to their particles, on a page of their own"))
		workspace.Show(PanelId::Effects);
	y += FieldHeight() + Pixels(8);
	const auto line = [&](const char* name, const std::string& text)
	{
		TextIn(window->DrawList, {left, y}, {left + names, y + FieldHeight()}, name, s_Colors.Dim);
		TextIn(window->DrawList, {left + names, y}, {left + width, y + FieldHeight()}, text, s_Colors.Text);
		y += FieldHeight();
	};
	const auto listed = [](const auto& all)
	{
		std::string text;
		for (const auto& each : all)
			text += (text.empty() ? "" : ", ") + each.Name;
		return text.empty() ? "None" : text;
	};
	const ParticleSpan span = SpanOf(**effect, {});
	line("Emitters", listed((*effect)->Emitters));
	line("Parameters", listed((*effect)->Parameters));
	line("Lasts",
		std::isfinite(span.Emission) ? std::format("{:.3g} s", span.Emission + span.Life) : "Until it is stopped");
	ImGui::SetCursorScreenPos({left, y});
	ImGui::Dummy({0, 0});
}

} // namespace Engine::Editor::Ui
