#include "Editor/Window/SoundPlayer.h"

#include "Editor/Window/Widgets.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

std::string ClockTime(double seconds) // "0:03.2", and "3:25" for what is long.
{
	const int minutes = static_cast<int>(seconds / 60);
	const double rest = seconds - minutes * 60;
	return minutes > 0 ? std::format("{}:{:02}", minutes, static_cast<int>(rest))
					   : std::format("0:{:04.1f}", std::floor(rest * 10) / 10);
}

void Listen(Workspace& workspace, AssetId sound, double start)
{
	workspace.NoteUse(sound);
	workspace.Run(
		"Sound.Play", Json::MakeObject({{"Sound", sound.ToText()}, {"How", Json::MakeObject({{"Start", start}})}}));
}

} // namespace

bool IsListeningTo(const Workspace& workspace, AssetId sound)
{
	const std::optional<SoundDesk::Listening> now = workspace.Edited.Sounds().NowListening();
	return now && now->Sound == sound;
}

void SwitchListening(Workspace& workspace, AssetId sound)
{
	if (IsListeningTo(workspace, sound))
		workspace.Run("Sound.Stop");
	else
		Listen(workspace, sound, 0);
}

void SoundPlayer::Draw(Workspace& workspace, AssetId id)
{
	AssetDatabase& assets = workspace.Edited.Assets();
	if (m_Id != id || m_Revision != assets.Revision())
	{
		Result<std::shared_ptr<const Sound>> sound = assets.Load<Sound>(id);
		m_Shown = sound ? sound.Take() : nullptr;
		m_Id = id;
		m_Revision = assets.Revision();
	}
	if (!m_Shown)
		return; // Whatever is wrong with it is said where it is chosen.
	const std::optional<SoundDesk::Listening> now = workspace.Edited.Sounds().NowListening();
	const bool isPlayed = now && now->Sound == id;
	if (isPlayed)
		workspace.StayAwake(); // The line moves.

	ImGui::PushID("listen");
	const ImVec2 at(ImGui::GetCursorScreenPos().x + Pixels(10), ImGui::GetCursorScreenPos().y + Pixels(4));
	const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x - Pixels(10);
	ImGui::SetCursorScreenPos(at);
	if (Button(isPlayed ? "Stop###switch" : "Listen###switch", isPlayed ? Icon::Stop : Icon::Play,
			{.IsFlat = false, .Width = Pixels(82)}, isPlayed ? "" : "Plays it as its file is"))
		SwitchListening(workspace, id);

	const double length = m_Shown->Seconds();
	const std::string times =
		isPlayed ? std::format("{} / {}", ClockTime(now->Seconds), ClockTime(length)) : ClockTime(length);
	const float left = at.x + Pixels(92), end = std::max(left + 1, right - Pixels(92)),
				middle = at.y + FieldHeight() / 2;
	ImDrawList* list = ImGui::GetWindowDrawList();
	ImGui::SetCursorScreenPos({left, at.y});
	if (ImGui::InvisibleButton("line", {end - left, FieldHeight()}))
		Listen(workspace, id, length * std::clamp((ImGui::GetIO().MousePos.x - left) / (end - left), 0.0f, 0.999f));
	Hint("Click to listen from there");
	const float share = isPlayed ? std::clamp(now->Seconds / now->Length, 0.0f, 1.0f) : 0;
	const float half = ImGui::IsItemHovered() ? Pixels(3) : Pixels(2);
	list->AddRectFilled({left, middle - half}, {end, middle + half}, s_Colors.Button, half);
	if (isPlayed)
		list->AddRectFilled({left, middle - half}, {left + (end - left) * share, middle + half}, s_Colors.Accent, half);
	TextIn(list, {end + Pixels(8), at.y}, {right, at.y + FieldHeight()}, times, s_Colors.Dim, 1);
	ImGui::SetCursorScreenPos({at.x - Pixels(10), at.y + FieldHeight() + Pixels(6)});
	ImGui::Dummy({1, 0});
	ImGui::PopID();
}

} // namespace Engine::Editor::Ui
