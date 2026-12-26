// The right of the page VFX: the values of what is chosen on the cards.
#include "Editor/Window/Effects/EffectsPanel.h"

#include <algorithm>
#include <format>

namespace Engine::Editor::Ui
{

void EffectsPanel::DrawSide(ImVec2 size)
{
	ImGui::PushStyleColor(ImGuiCol_ChildBg, s_Colors.Panel);
	const bool isSeen = ImGui::BeginChild("values", size, 0, ImGuiWindowFlags_NoNavInputs);
	ImGui::PopStyleColor();
	if (isSeen)
	{
		const ImVec2 at = ImGui::GetWindowPos();
		const float left = at.x + Pixels(8), width = size.x - Pixels(14);
		ImGui::SetCursorScreenPos({left, at.y + Pixels(4)});
		DrawCrumbs(width);
		ImGui::SetCursorScreenPos({left, at.y + Pixels(4) + FieldHeight() + Pixels(3)});
		const ParticleModule* module = ChosenModule();
		DrawWords(module                           ? InfoOf(module->Kind).Note
				  : m_Chosen.What == Part::Effect  ? "What belongs to all of its emitters"
				  : m_Chosen.What == Part::Emitter ? "When and how many particles it makes"
												   : "How each of its particles is drawn",
			s_Colors.Dim, width);
		ImGui::SetCursorScreenPos({at.x, ImGui::GetCursorScreenPos().y});
		ImGui::BeginChild("rows", {0, 0}, 0, ImGuiWindowFlags_NoNavInputs);
		ImGui::BeginDisabled(!CanEdit());
		DrawValues();
		ImGui::EndDisabled();
		ImGui::Dummy({1, Pixels(12)});
		DragNamesWidth(m_Workspace.Settings().NamesWidth);
		ImGui::EndChild();
		ImGui::GetWindowDrawList()->AddRectFilled(at, {at.x + 1, at.y + size.y}, s_Colors.Line);
	}
	ImGui::EndChild();
}

// "Campfire > Smoke > Turbulence": where one is, and the way back.
void EffectsPanel::DrawCrumbs(float width)
{
	const ImVec2 at = ImGui::GetCursorScreenPos();
	ImDrawList* list = ImGui::GetWindowDrawList();
	const AssetEntry* entry = m_Workspace.Edited.Assets().Find(m_Asset);
	const ParticleModule* module = ChosenModule();
	const float eye = module || m_Chosen.What == Part::Emitter ? Pixels(26) : 0, arrow = Pixels(12);
	std::vector<std::string> names{entry ? entry->Name : ""};
	if (m_Chosen.What != Part::Effect)
		names.push_back(ChosenEmitter().Name);
	if (module)
		names.push_back(InfoOf(module->Kind).Name);
	else if (m_Chosen.What == Part::Look)
		names.push_back("What It Looks Like");
	const size_t last = names.size() - 1;

	// The last one has the room it needs; the others share what is left.
	PushFace(Face::Strong);
	const float own = TextWidth(names[last]) + Pixels(4);
	PopFace();
	const float room = width - eye, share = last ? std::max((room - own) / float(last) - arrow, Pixels(34)) : 0;
	const Choice chosen = m_Chosen;
	float x = at.x;
	for (size_t i = 0; i < last; i++)
	{
		const float wide = std::min(TextWidth(names[i]) + Pixels(16), share);
		ImGui::SetCursorScreenPos({x, at.y});
		if (Button(std::format("{}###crumb {}", names[i], i).c_str(), Icon::None, {.Width = wide},
				i == 0 ? "All of the effect: its parameters, and when it is shown" : "The emitter itself"))
			ChooseShown(i == 0 ? Choice() : Choice{.What = Part::Emitter, .Emitter = chosen.Emitter});
		x += wide;
		DrawIcon(list, Icon::Right, {x + Pixels(1), at.y + std::floor((FieldHeight() - Pixels(9)) / 2)}, Pixels(9),
			s_Colors.Faint);
		x += arrow;
	}
	PushFace(Face::Strong);
	TextIn(list, {x + Pixels(4), at.y}, {at.x + room, at.y + FieldHeight()}, names[last], s_Colors.Bright);
	PopFace();
	if (eye == 0 || m_Chosen != chosen)
		return;
	const bool isOn = module ? module->IsOn : ChosenEmitter().IsOn;
	ImGui::SetCursorScreenPos({at.x + room, at.y});
	if (Button("##chosen on", isOn ? Icon::Eye : Icon::EyeOff,
			{.IsEnabled = CanEdit(), .Width = eye, .IconSize = 14, .IconColor = s_Colors.Dim},
			isOn ? "Leave it out" : "Take it in again", "H"))
		Switch(m_Chosen);
}

void EffectsPanel::DrawValues()
{
	const Choice& chosen = m_Chosen;
	if (chosen.What == Part::Effect)
	{
		static const ParticleEffect standard;
		m_Rows.Draw(m_Workspace,
			{.Name = "Effect",
				.What = &TypeOf<ParticleEffect>(),
				.Values = {m_Effect.get()},
				.Standard = &standard,
				.Set = [this](const PropertyChange& change) { Set(WithRenamed(change.Values), change.IsDone); },
				.Without = {"Emitters"}},
			{});
		return;
	}
	const ParticleEmitter& emitter = ChosenEmitter();
	// Later than now something else may be chosen, so the place is kept with it.
	const auto setBelow = [this](std::string path)
	{
		return [this, path = std::move(path)](const PropertyChange& change)
		{
			Json values = Json::MakeObject();
			for (const Json::Member& each : change.Values.AsObject())
				values.Set(std::format("{}.{}", path, each.Name), each.Value);
			Set(std::move(values), change.IsDone);
		};
	};
	const std::string path = std::format("Emitters[{}]", chosen.Emitter),
					  key = std::format("{} {}", m_Asset.ToText(), emitter.Name);
	if (const ParticleModule* module = ChosenModule())
	{
		const ParticleModuleInfo& info = InfoOf(module->Kind);
		AnyValue values(*info.Values);
		const AnyValue standard(*info.Values);
		if (!FromJson(*info.Values, values.Data(), module->Values, info.Name)) // It was read, so it is good.
			return;
		const std::string list = TextOfList(chosen.What).Field;
		m_Rows.Draw(m_Workspace,
			{.Name = std::format("{} {} {}", key, list, chosen.Module),
				.What = info.Values,
				.Values = {values.Data()},
				.Standard = standard.Data(),
				.Set =
					[this, id = m_Asset, name = emitter.Name, list, index = chosen.Module](const PropertyChange& change)
				{
					if (!change.Values.AsObject().empty())
						m_Workspace.Run("Particles.SetModule",
							Json::MakeObject({{"Effect", id.ToText()}, {"Emitter", name}, {"In", list},
								{"Index", static_cast<int64_t>(index)}, {"Values", change.Values}}),
							{.MergeKey = m_Workspace.DragKey()});
					if (change.IsDone)
						m_Workspace.EndDrag();
				},
				.Effect = m_Effect.get()},
			{});
	}
	else if (chosen.What == Part::Look)
	{
		static const ParticleLook standard;
		m_Rows.Draw(m_Workspace,
			{.Name = key + " Look",
				.What = &TypeOf<ParticleLook>(),
				.Values = {&emitter.Look},
				.Standard = &standard,
				.Set = setBelow(path + ".Look"),
				.Effect = m_Effect.get()},
			{});
	}
	else
	{
		static const ParticleEmitter standard;
		m_Rows.Draw(m_Workspace,
			{.Name = key,
				.What = &TypeOf<ParticleEmitter>(),
				.Values = {&emitter},
				.Standard = &standard,
				.Set = setBelow(path),
				.Without = {"IsOn", "Start", "Update", "Look"},
				.Effect = m_Effect.get()},
			{});
	}
}

} // namespace Engine::Editor::Ui
