#include "Editor/Window/Settings/LayersPage.h"

#include "Editor/Window/Settings/ListRow.h"
#include "Editor/Window/Widgets.h"
#include "Engine/Reflect/Value.h"

#include <algorithm>
#include <format>
#include <utility>

namespace Engine::Editor::Ui
{

namespace
{

std::string FreeLayerName(const std::vector<CollisionLayer>& all)
{
	std::string name = "Layer";
	for (int i = 2; std::ranges::find(all, name, &CollisionLayer::Name) != all.end(); i++)
		name = std::format("Layer {}", i);
	return name;
}

} // namespace

bool IsIgnored(const CollisionLayer& one, const CollisionLayer& other)
{
	return std::ranges::find(one.Ignores, other.Name) != one.Ignores.end() ||
		   std::ranges::find(other.Ignores, one.Name) != other.Ignores.end();
}

void SetIgnored(CollisionLayer& one, CollisionLayer& other, bool isIgnored)
{
	std::erase(one.Ignores, other.Name);
	std::erase(other.Ignores, one.Name);
	if (isIgnored)
		one.Ignores.push_back(other.Name);
}

void LayersPage::Draw()
{
	WrappedText("Colliders name the layer they are on. Everything meets everything, but for what is unticked here.",
		s_Colors.Dim);
	for (size_t i = 0; i < Layers->size(); i++)
		DrawLayer(i);
	ImGui::Dummy({1, Pixels(8)});
	ImGui::SetCursorPosX(Pixels(10));
	const bool isRoom = Layers->size() < CollisionLayer::Most;
	if (Button("Add Layer", Icon::Plus, {.IsEnabled = isRoom, .IsFlat = false},
			isRoom ? "" : "There can be no more of them"))
		m_Changes.push_back(
			[this](std::vector<CollisionLayer>& all)
			{
				all.push_back({.Name = FreeLayerName(all), .Ignores = {}});
				m_Unfolded.insert(all.back().Name);
			});
}

void LayersPage::DrawLayer(size_t index)
{
	const CollisionLayer& layer = (*Layers)[index];
	const bool isOpen = m_Unfolded.contains(layer.Name);
	const std::string id = std::format("layer {}", index);
	{
		ListRow row;
		if (FoldButton(std::format("##{}", id).c_str(), isOpen, row.Left(20)))
		{
			if (isOpen)
				m_Unfolded.erase(layer.Name);
			else
				m_Unfolded.insert(layer.Name);
		}
		std::string name = layer.Name;
		if (TextField(std::format("##{} name", id).c_str(), name, row.Left(170)))
			m_Changes.push_back(
				[this, index, name](std::vector<CollisionLayer>& all)
				{
					const std::string before = all[index].Name;
					// One that is refused stays as it is.
					if (!name.empty() && std::ranges::find(all, name, &CollisionLayer::Name) == all.end() &&
						m_Unfolded.erase(before) > 0)
						m_Unfolded.insert(name);
					all[index].Name = name;
					for (CollisionLayer& each : all)
						std::ranges::replace(each.Ignores, before, name);
				});
		Hint("Colliders that have the old name keep it when this is changed, and meet everything then");
		row.Right(24);
		if (Button(std::format("##{} remove", id).c_str(), Icon::Trash, {.Width = Pixels(24), .IconSize = 14},
				"Take the layer out. Colliders that name it meet everything then"))
			m_Changes.push_back(
				[index](std::vector<CollisionLayer>& all)
				{
					for (CollisionLayer& each : all)
						std::erase(each.Ignores, all[index].Name);
					all.erase(all.begin() + static_cast<ptrdiff_t>(index));
				});
		if (!isOpen)
		{
			std::string ignored;
			for (const CollisionLayer& other : *Layers)
				if (IsIgnored(layer, other))
					ignored += (ignored.empty() ? "passes through " : ", ") + other.Name;
			row.Words(ignored.empty() ? "meets everything" : ignored, s_Colors.Dim);
		}
	}
	if (!isOpen)
		return;
	for (size_t other = 0; other < Layers->size(); other++)
	{
		ListRow row(26);
		row.Left(20);
		bool isMet = !IsIgnored(layer, (*Layers)[other]);
		if (CheckBox(std::format("##{} meets {}", id, other).c_str(), isMet))
			m_Changes.push_back([index, other, isMet](std::vector<CollisionLayer>& all)
				{ SetIgnored(all[index], all[other], !isMet); });
		row.Words(
			other == index ? "Meets others of its own" : std::format("Meets {}", (*Layers)[other].Name), s_Colors.Text);
	}
}

void LayersPage::CarryOut(Workspace& workspace)
{
	for (const auto& change : std::exchange(m_Changes, {}))
	{
		std::vector<CollisionLayer> all = workspace.Edited.Project()->CollisionLayers;
		change(all);
		workspace.Run(
			"Project.Set", Json::MakeObject({{"Values", Json::MakeObject({{"CollisionLayers", ToJson(all)}})}}));
	}
}

} // namespace Engine::Editor::Ui
