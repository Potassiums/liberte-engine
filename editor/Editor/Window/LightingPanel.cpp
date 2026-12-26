#include "Editor/Window/LightingPanel.h"

#include "Editor/Window/Widgets.h"

#include <imgui_internal.h>

#include <algorithm>
#include <format>

namespace Engine::Editor::Ui
{

void LightingPanel::Draw(Workspace& workspace)
{
	struct Part
	{
		const char* Component;
		const char* Name; // Of the entity that is made for it.
		const char* Note;
	};
	constexpr Part parts[] = {
		{"Atmosphere", "Atmosphere", "A sky with sun, moon and clouds by the time of day, and its light"},
		{"Sky", "Plain Sky", "One colour or a picture all around, and its light"},
		{"DirectionalLight", "Directional Light", "Light from far away, like the sun's"},
		{"PostEffects", "Post Effects", "Exposure, glow and the picture's colours"},
	};
	const World& world = workspace.Edited.Shown();
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const float left = window->InnerRect.Min.x, right = window->InnerRect.Max.x;
	const float y = ImGui::GetCursorScreenPos().y + Pixels(6);
	ImGui::SetCursorScreenPos({left + Pixels(8), y});
	bool& hasAll = workspace.Settings().AllLighting;
	constexpr RowChoice modes[] = {{"Simple"}, {"Advanced"}};
	int mode = hasAll ? 1 : 0;
	if (WordChoice(mode, modes, right - left - Pixels(16)))
		hasAll = mode == 1;
	float below = y + FieldHeight() + Pixels(6);
	if (hasAll)
	{
		ImGui::SetCursorScreenPos({left + Pixels(8), below});
		SearchField("search lighting", "Search...", m_Filter.Words, right - left - Pixels(16));
		below += FieldHeight() + Pixels(6);
	}
	ImGui::SetCursorScreenPos({left, below});

	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	ImGui::BeginChild("rows", {0, 0}, 0, ImGuiWindowFlags_NoNavInputs);
	std::vector<const Part*> missing;
	size_t shown = 0;
	ImGui::BeginDisabled(!workspace.IsEditing());
	if (!hasAll)
		m_Simple.Draw(workspace);
	for (const Part& part : parts)
	{
		const ComponentType* type = world.Registry().Find(part.Component);
		if (!type)
			continue;
		std::vector<Entity> having;
		for (const World::OutlineEntry& entry : world.Outline())
			if (world.TryGet(entry.At, *type))
				having.push_back(entry.At);
		if (having.empty())
			missing.push_back(&part);
		if (!hasAll)
			continue;
		for (const Entity entity : having)
		{
			ImGui::PushID(static_cast<int>(entity));
			const std::string name = WordsOf(part.Component);
			// By the entity's name as well, if that says more.
			shown += m_Sections.Draw(workspace, {entity}, *type, m_Filter,
				having.size() > 1 || world.NameOf(entity) != name ? std::format("{} ({})", name, world.NameOf(entity))
																  : name);
			ImGui::PopID();
		}
	}
	if (m_Filter.Words.empty() || !hasAll)
	{
		ImGui::Dummy({1, Pixels(8)});
		for (const Part* part : missing)
		{
			// The scene has one kind of sky. The other one is offered only where there is none.
			const bool isSky = part == &parts[0] || part == &parts[1];
			if (isSky && std::ranges::find(missing, part == &parts[0] ? &parts[1] : &parts[0]) == missing.end())
				continue;
			ImGui::SetCursorPosX(Pixels(10));
			if (Button(std::format("Add {}", part->Name).c_str(), IconOfComponent(part->Component),
					{.IsFlat = false, .Width = Pixels(200)}, part->Note))
				m_Sections.Rows().Later(
					[&workspace, part = *part]
					{
						Json components = Json::MakeObject({{part.Component, Json::MakeObject()}});
						if (std::string_view(part.Component) == "DirectionalLight") // It shines where it is turned to.
							components.Set("Transform", Json::MakeObject({{"Rotation", ToJson(vec3(-50, 30, 0))}}));
						workspace.Run("Entity.Create",
							Json::MakeObject({{"Name", part.Name}, {"Parent", ToJson(workspace.PlaceOfNew({}).Parent)},
								{"Components", std::move(components)}}));
					});
			ImGui::Dummy({1, Pixels(4)});
		}
	}
	else if (shown == 0)
		EmptyNote(Icon::Search, "No property is called that");
	ImGui::EndDisabled();
	ImGui::Dummy({1, Pixels(12)});
	ImGui::EndChild();
	ImGui::PopStyleVar();
	m_Sections.CarryOut();
	m_Simple.CarryOut();
}

} // namespace Engine::Editor::Ui
