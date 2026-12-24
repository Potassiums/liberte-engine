#include "Editor/Window/Actions.h"

#include "Editor/Window/Widgets.h"

namespace Engine::Editor::Ui
{

std::string NameOfKeys(ImGuiKeyChord keys)
{
	if (keys == 0)
		return {};
	std::string name;
	for (const auto& [mod, shown] :
		{std::pair(ImGuiMod_Ctrl, "Ctrl+"), {ImGuiMod_Shift, "Shift+"}, {ImGuiMod_Alt, "Alt+"}})
		if (keys & mod)
			name += shown;
	const ImGuiKey key = static_cast<ImGuiKey>(keys & ~ImGuiMod_Mask_);
	switch (key)
	{
	case ImGuiKey_GraveAccent:
		return name + "`";
	case ImGuiKey_Equal:
		return name + "=";
	case ImGuiKey_Minus:
		return name + "-";
	case ImGuiKey_Escape:
		return name + "Esc";
	case ImGuiKey_Delete:
		return name + "Del";
	case ImGuiKey_Keypad5:
		return name + "Num 5";
	default:
		return name + ImGui::GetKeyName(key);
	}
}

std::string ActionTable::KeysOf(ActionId id) const
{
	return NameOfKeys((*this)[id].Keys);
}

bool ActionTable::Button(ActionId id, bool hasName) const
{
	const Action& action = (*this)[id];
	const std::string label = (hasName ? "" : "##") + std::string(action.Name);
	const std::string hint = *action.Note ? std::string(action.Name) + "\n" + action.Note : action.Name;
	if (!Ui::Button(label.c_str(), action.Look,
			{.IsOn = IsOn(id), .IsEnabled = Can(id), .Width = hasName ? 0 : Pixels(28)}, hint, KeysOf(id).c_str()))
		return false;
	Run(id);
	return true;
}

bool ActionTable::MenuItem(ActionId id, const char* name) const
{
	const Action& action = (*this)[id];
	const bool isPicked = Ui::MenuItem(name ? name : action.Name, action.Look, KeysOf(id).c_str(), IsOn(id), Can(id));
	if (isPicked)
		Run(id);
	return isPicked;
}

void ActionTable::ReadKeys(bool isForScene) const
{
	const ImGuiKeyChord held = ImGui::GetIO().KeyMods;
	for (const Action& action : m_Actions)
	{
		if (action.IsForScene && !isForScene)
			continue;
		const auto isPressed = [&](ImGuiKeyChord keys)
		{
			return keys != 0 && (keys & ImGuiMod_Mask_) == held &&
				   ImGui::IsKeyPressed(static_cast<ImGuiKey>(keys & ~ImGuiMod_Mask_), action.Repeats);
		};
		if (action.Run && (isPressed(action.Keys) || isPressed(action.OtherKeys)) && (!action.Can || action.Can()))
		{
			action.Run();
			return; // One at a time: what the next one is for may be gone.
		}
	}
}

} // namespace Engine::Editor::Ui
