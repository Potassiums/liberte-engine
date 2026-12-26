#include "Editor/Window/AssetField.h"

#include "Editor/Window/Widgets.h"

#include <algorithm>
#include <format>

namespace Engine::Editor::Ui
{

bool AssetField::Draw(
	Workspace& workspace, AssetId& asset, std::string_view kind, float width, const AssetFieldLook& look)
{
	const AssetDatabase& assets = workspace.Edited.Assets();
	const AssetId id = asset;
	const AssetEntry* now = assets.Find(id);
	const auto fits = [&](const AssetEntry& entry)
	{ return kind.empty() || kind == AnyAssetKind || entry.Kind == kind; };
	bool isChanged = false;
	const float show = now && !look.IsMixed ? Pixels(26) : 0;
	const bool isPressed = Button(std::format("{}###asset", look.IsMixed ? "several"
															: !id        ? look.None
															: now        ? now->Name
																		 : "Missing")
									  .c_str(),
		now && !look.IsMixed ? IconOfAsset(now->Kind) : Icon::None,
		{.IsFlat = false, .Opens = true, .Width = width - show, .IconColor = id && !now ? s_Colors.Bad : 0},
		now ? now->Path.empty() ? "The engine brings it" : now->Path : std::string());
	if (ImGui::BeginDragDropTarget())
	{
		const ImGuiPayload* payload = ImGui::GetDragDropPayload();
		const AssetEntry* dragged = payload && payload->IsDataType(s_AssetPayload)
										? assets.Find(*static_cast<const AssetId*>(payload->Data))
										: nullptr;
		if (dragged && fits(*dragged) && ImGui::AcceptDragDropPayload(s_AssetPayload))
		{
			asset = dragged->Id;
			isChanged = true;
			workspace.NoteUse(dragged->Id);
		}
		ImGui::EndDragDropTarget();
	}
	const float wide = std::max(width, Pixels(260));
	if (BeginPicker("assets", isPressed, m_Words, wide))
	{
		ImGui::BeginChild("list", {wide, Pixels(320)});
		if (look.HasNone && ChoiceRow(look.None, Icon::None, !id && !look.IsMixed))
		{
			asset = {};
			isChanged = true;
			ImGui::CloseCurrentPopup();
		}
		std::vector<const AssetEntry*> found;
		for (const AssetEntry* entry : assets.All())
			if (fits(*entry) && HasWords(entry->Name + " " + entry->Path, m_Words))
				found.push_back(entry);
		ImGuiListClipper clipper;
		clipper.Begin(static_cast<int>(found.size()));
		while (clipper.Step())
			for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
			{
				const AssetEntry& entry = *found[static_cast<size_t>(i)];
				if (ChoiceRow(std::format("{}###{}", entry.Name, entry.Id.ToText()).c_str(), IconOfAsset(entry.Kind),
						entry.Id == id && !look.IsMixed, entry.Path.empty() ? "The engine brings it" : entry.Path))
				{
					asset = entry.Id;
					isChanged = true;
					workspace.NoteUse(entry.Id);
					ImGui::CloseCurrentPopup();
				}
			}
		ImGui::EndChild();
		EndPopupMenu();
	}
	if (show == 0)
		return isChanged;
	ImGui::SameLine(0, Pixels(2));
	if (Button("##show asset", Icon::Browser, {.Width = Pixels(24), .IconSize = 14, .IconColor = s_Colors.Dim},
			"Show it in the Content Browser"))
		workspace.ShowAsset(id);
	return isChanged;
}

} // namespace Engine::Editor::Ui
