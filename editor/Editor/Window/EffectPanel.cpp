#include "Editor/Window/EffectPanel.h"

#include "Editor/Window/ItemBook.h"
#include "Engine/Particles/EmitterStarters.h"
#include "Engine/Particles/ParticleProgram.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float RowPoints = 28; // As the rows of PropertyRows.

std::string NameOf(EmitterStart start)
{
	return TypeOf<EmitterStart>().Values[static_cast<size_t>(start)].Name;
}

Icon IconOf(EmitterStart start)
{
	switch (start)
	{
	case EmitterStart::Fountain:
		return Icon::Drop;
	case EmitterStart::Smoke:
		return Icon::Cloud;
	case EmitterStart::Dust:
		return Icon::Wind;
	case EmitterStart::Shards:
		return Icon::Cube;
	case EmitterStart::Empty:
		return Icon::Axes;
	default:
		return Icon::Effect;
	}
}

// What a module says while it is folded: its first value.
std::string RemarkOf(const Type& type, const void* values)
{
	for (const Field& field : type.Fields)
	{
		const void* value = static_cast<const char*>(values) + field.Offset;
		if (!Counts(type, field, value) && !field.GoesWith.empty())
			continue;
		if (field.ValueType == &TypeOf<ParticleNumber>())
		{
			const auto& number = *static_cast<const ParticleNumber*>(value);
			const std::string unit = field.Unit.empty() ? "" : field.Unit == "degrees" ? "\xC2\xB0" : " " + field.Unit;
			switch (number.Kind)
			{
			case ParticleValueKind::Constant:
				return std::format("{:.4g}{}", number.Value, unit);
			case ParticleValueKind::Random:
				return std::format("{:.4g} to {:.4g}{}", number.Value, number.Most, unit);
			case ParticleValueKind::Curve:
				return "curve";
			case ParticleValueKind::Parameter:
				return number.Parameter;
			}
		}
		if (field.ValueType->Kind == TypeKind::Enum)
			return WordsOf(ToJson(*field.ValueType, value).AsString());
		break;
	}
	return {};
}

} // namespace

// --- changing ---

void EffectPanel::Set(Workspace& workspace, Json values, bool isDone)
{
	m_Rows->Later(
		[&workspace, id = m_Asset, values = std::move(values), isDone]
		{
			if (!values.AsObject().empty())
				workspace.Run("Asset.Set", Json::MakeObject({{"Asset", id.ToText()}, {"Values", values}}),
					{.MergeKey = workspace.DragKey()});
			if (isDone)
				workspace.EndDrag();
		});
}

Json EffectPanel::WithRenamed(Json values) const
{
	ParticleEffect renamed = *m_Effect;
	for (size_t i = 0; i < renamed.Parameters.size(); i++)
		if (const Json* const name = values.Find(std::format("Parameters[{}].Name", i)))
			renamed.RenameParameter(i, name->AsString());
	if (renamed.Emitters != m_Effect->Emitters)
		values.Set("Emitters", ToJson(renamed.Emitters));
	return values;
}

void EffectPanel::SetEmitters(
	Workspace& workspace, const std::function<void(std::vector<ParticleEmitter>& all)>& change)
{
	std::vector<ParticleEmitter> all = m_Effect->Emitters;
	change(all);
	Set(workspace, Json::MakeObject({{"Emitters", ToJson(all)}}));
}

void EffectPanel::SetList(Workspace& workspace, size_t emitter, const Stack& stack,
	const std::function<void(std::vector<ParticleModule>& all)>& change)
{
	std::vector<ParticleModule> all = stack.List;
	change(all);
	Set(workspace, Json::MakeObject({{std::format("Emitters[{}].{}", emitter, stack.Field), ToJson(all)}}));
}

// --- what is seen ---

void EffectPanel::Draw(Workspace& workspace, const AssetEntry& entry, PropertyRows& rows)
{
	m_Rows = &rows;
	if (m_Asset != entry.Id)
	{
		m_Asset = entry.Id;
		m_Seconds = 0;
		m_IsHeld = false;
		m_Look = {};
	}
	const Result<std::shared_ptr<const ParticleEffect>> effect =
		workspace.Edited.Assets().Load<ParticleEffect>(m_Asset);
	if (!effect)
	{
		EmptyNote(Icon::Warning, "The effect cannot be read", effect.GetError().Describe().c_str());
		return;
	}
	m_Effect = *effect;
	m_Values.clear();
	DrawPreview(workspace);
	const bool canChange = workspace.Edited.Assets().EditableTypeOf(m_Asset) != nullptr;
	ImGui::BeginDisabled(!canChange);
	DrawAdding(workspace);
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	ImGui::BeginChild("emitters", {0, 0}, 0, ImGuiWindowFlags_NoNavInputs);
	for (size_t i = 0; i < m_Effect->Emitters.size(); i++)
		DrawEmitter(workspace, i);
	bool isOpen = !m_Folded.contains("whole");
	Section("All of It###whole effect", isOpen, Icon::Gear);
	if (isOpen)
		m_Folded.erase("whole");
	else
		m_Folded.insert("whole");
	if (isOpen)
	{
		static const ParticleEffect standard;
		rows.Draw(workspace,
			{.Name = "Effect",
				.What = &TypeOf<ParticleEffect>(),
				.Values = {m_Effect.get()},
				.Standard = &standard,
				.Set = [this, &workspace](const PropertyChange& change)
				{ Set(workspace, WithRenamed(change.Values), change.IsDone); },
				.Without = {"Emitters"}},
			{});
	}
	ImGui::Dummy({1, Pixels(12)});
	DragNamesWidth(workspace.Settings().NamesWidth);
	ImGui::EndChild();
	ImGui::PopStyleVar();
	ImGui::EndDisabled();
}

void EffectPanel::DrawPreview(Workspace& workspace)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	ImDrawList* list = window->DrawList;
	const ImGuiIO& io = ImGui::GetIO();
	const float left = window->InnerRect.Min.x + Pixels(8), right = window->InnerRect.Max.x - Pixels(8),
				top = ImGui::GetCursorScreenPos().y, width = std::max(right - left, 16.0f),
				height = std::floor(std::min(width * 0.62f, Pixels(280)));
	const ImVec2 low(left, top), high(left + width, top + height);

	const ParticleSpan span = SpanOf(*m_Effect, {});
	const double all = span.Emission + span.Life + 0.5; // It begins again a little after it is over.
	if (!m_IsHeld)
	{
		m_Seconds += static_cast<double>(io.DeltaTime);
		if (std::isfinite(all) && m_Seconds > all)
			m_Seconds = 0;
		workspace.StayAwake();
	}
	list->AddRectFilled(low, high, s_Colors.Well, Pixels(4));
	if (workspace.Frame.HasCard)
	{
		m_Pictures.Wish(m_Asset, m_Seconds, m_Look, uvec2(width, height));
		if (const ImTextureID picture = m_Pictures.Now(); picture != ImTextureID_Invalid)
			list->AddImageRounded(picture, low, high, {0, 0}, {1, 1}, IM_COL32_WHITE, Pixels(4));
	}
	list->AddRect(low, high, s_Colors.Edge, Pixels(4));

	// The buttons first: what is drawn first has the mouse first.
	const float each = Pixels(26), y = high.y - each - Pixels(5);
	const auto button = [&](float x, const char* id, Icon icon, bool isOn, const char* hint)
	{
		ImGui::SetCursorScreenPos({x, y});
		return Button(id, icon, {.IsOn = isOn, .Width = each, .Height = each}, hint);
	};
	if (button(low.x + Pixels(5), "##from start", Icon::ToStart, false, "From the beginning"))
		m_Seconds = 0;
	if (button(low.x + Pixels(5) + each, "##hold effect", m_IsHeld ? Icon::Play : Icon::Pause, false,
			m_IsHeld ? "Go on" : "Hold it"))
		m_IsHeld = !m_IsHeld;
	if (button(high.x - Pixels(5) - each, "##effect floor", Icon::Plane, m_Look.HasFloor, "A floor below it"))
		m_Look.HasFloor = !m_Look.HasFloor;
	TextIn(list, {low.x + Pixels(12) + 2 * each, y}, {high.x - Pixels(10) - each, y + each},
		workspace.Frame.HasCard ? std::format("{:.1f} s, {} particles", m_Seconds, m_Pictures.Particles())
								: std::format("{:.1f} s", m_Seconds),
		s_Colors.Dim);

	ImGui::SetCursorScreenPos(low);
	ImGui::InvisibleButton("effect preview", {width, y - low.y});
	NameItem(ImGui::GetItemID(), "effect preview");
	if (ImGui::IsItemActive() && !ImGui::IsItemActivated()) // Else it would turn by what the mouse did before.
	{
		constexpr float turn = 2 * std::numbers::pi_v<float>;
		if (io.KeyShift)
			m_Look.Height = std::clamp(m_Look.Height + io.MouseDelta.y * m_Look.Away / height, -100.0f, 100.0f);
		else
		{
			m_Look.Yaw = std::remainder(m_Look.Yaw + io.MouseDelta.x * 0.011f / ThemeScale(), turn);
			m_Look.Pitch = std::clamp(m_Look.Pitch + io.MouseDelta.y * 0.011f / ThemeScale(), -1.45f, 1.45f);
		}
	}
	if (ImGui::IsItemHovered())
	{
		ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
		if (io.MouseWheel != 0)
			m_Look.Away = std::clamp(m_Look.Away * std::pow(0.88f, io.MouseWheel), 0.3f, 200.0f);
		if (ImGui::IsMouseDoubleClicked(0))
			m_Look = {.HasFloor = m_Look.HasFloor};
		ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
	}
	Hint("Drag to look from elsewhere, with Shift to look higher or lower; the wheel goes nearer");
	ImGui::SetCursorScreenPos({window->InnerRect.Min.x, high.y + Pixels(6)});
}

void EffectPanel::DrawAdding(Workspace& workspace)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const ImVec2 at(window->InnerRect.Min.x + Pixels(8), ImGui::GetCursorScreenPos().y);
	ImGui::SetCursorScreenPos(at);
	if (Button(
			"Add Emitter", Icon::Plus, {.IsFlat = false, .Opens = true}, "Another source of particles in this effect"))
		ImGui::OpenPopup("starts");
	if (BeginPopupMenu("starts", {at.x, at.y + FieldHeight() + Pixels(2)}))
	{
		for (size_t i = 0; i < static_cast<size_t>(EmitterStart::Count); i++)
		{
			const auto start = static_cast<EmitterStart>(i);
			if (MenuItem(NameOf(start).c_str(), IconOf(start)))
				m_Rows->Later(
					[&workspace, id = m_Asset, start]
					{
						workspace.Run("Particles.AddEmitter",
							Json::MakeObject({{"Effect", id.ToText()}, {"From", NameOf(start)}}));
					});
		}
		EndPopupMenu();
	}
	ImGui::SetCursorScreenPos({window->InnerRect.Min.x, at.y + FieldHeight() + Pixels(6)});
}

void EffectPanel::DrawEmitter(Workspace& workspace, size_t index)
{
	const ParticleEmitter& emitter = m_Effect->Emitters[index];
	ImGui::PushID(static_cast<int>(index));
	const std::string key = std::format("emitter {}", index);
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float right = at.x + ImGui::GetContentRegionAvail().x;
	bool isOpen = !m_Folded.contains(key);
	Section(
		std::format("{}###{}", emitter.Name, key).c_str(), isOpen, Icon::Effect, emitter.IsOn ? "" : "off", Pixels(56));
	if (isOpen)
		m_Folded.erase(key);
	else
		m_Folded.insert(key);
	const bool wantsMenu = ImGui::IsItemHovered() && ImGui::IsMouseReleased(1);
	const ImVec2 below = ImGui::GetCursorScreenPos();
	ImGui::SetCursorScreenPos({right - Pixels(54), at.y + Pixels(1)});
	if (Button(std::format("##{} on", key).c_str(), emitter.IsOn ? Icon::Eye : Icon::EyeOff,
			{.Width = Pixels(26), .IconSize = 14, .IconColor = s_Colors.Dim},
			emitter.IsOn ? "Leave it out" : "Show it"))
		Set(workspace, Json::MakeObject({{std::format("Emitters[{}].IsOn", index), !emitter.IsOn}}));
	ImGui::SetCursorScreenPos({right - Pixels(28), at.y + Pixels(1)});
	if (Button(std::format("##{} menu", key).c_str(), Icon::Dots,
			{.Width = Pixels(26), .IconSize = 14, .IconColor = s_Colors.Dim}, "Duplicate, move, remove") ||
		wantsMenu)
		ImGui::OpenPopup("emitter");
	DrawEmitterMenu(workspace, index);
	ImGui::SetCursorScreenPos(below);
	if (isOpen)
	{
		static const ParticleEmitter standard;
		const PropertySource source{.Name = key,
			.What = &TypeOf<ParticleEmitter>(),
			.Values = {&emitter},
			.Standard = &standard,
			.Set =
				[this, &workspace, index](const PropertyChange& change)
			{
				Json values = Json::MakeObject();
				for (const Json::Member& each : change.Values.AsObject())
					values.Set(std::format("Emitters[{}].{}", index, each.Name), each.Value);
				Set(workspace, std::move(values), change.IsDone);
			},
			.Without = {"IsOn", "Start", "Update", "Look"},
			.Effect = m_Effect.get()};
		m_Rows->Draw(workspace, source, {});
		DrawStack(workspace, index,
			{"Start", "When a Particle Begins", "Done once to each, from the first to the last", emitter.Start});
		DrawStack(workspace, index,
			{"Update", "While It Lives", "Done to each in every step, from the first to the last", emitter.Update});
		if (DrawHead(
				key + " look", "What It Looks Like", "", WordsOf(ToJson(emitter.Look.Kind).AsString()), 0, 0, false))
		{
			static const ParticleLook plain;
			PropertySource look = source;
			look.Name = key + " Look";
			look.What = &TypeOf<ParticleLook>();
			look.Values = {&emitter.Look};
			look.Standard = &plain;
			look.Without = {};
			look.Depth = 1;
			look.Set = [set = source.Set](const PropertyChange& change)
			{
				PropertyChange inner{.IsDone = change.IsDone};
				for (const Json::Member& each : change.Values.AsObject())
					inner.Values.Set("Look." + each.Name, each.Value);
				set(inner);
			};
			m_Rows->Draw(workspace, look, {});
		}
	}
	ImGui::PopID();
}

void EffectPanel::DrawEmitterMenu(Workspace& workspace, size_t index)
{
	if (!BeginContextMenu("emitter"))
		return;
	const auto at = static_cast<ptrdiff_t>(index);
	const size_t count = m_Effect->Emitters.size();
	if (MenuItem("Duplicate", Icon::Duplicate))
		SetEmitters(workspace,
			[&](std::vector<ParticleEmitter>& all)
			{
				ParticleEmitter copy = all[index];
				copy.Name = m_Effect->FreeEmitterName(copy.Name);
				all.insert(all.begin() + at + 1, std::move(copy));
			});
	if (MenuItem("Move Up", Icon::Up, nullptr, false, index > 0))
		SetEmitters(workspace,
			[&](std::vector<ParticleEmitter>& all) { std::iter_swap(all.begin() + at, all.begin() + at - 1); });
	if (MenuItem("Move Down", Icon::Down, nullptr, false, index + 1 < count))
		SetEmitters(workspace,
			[&](std::vector<ParticleEmitter>& all) { std::iter_swap(all.begin() + at, all.begin() + at + 1); });
	if (MenuItem("Remove", Icon::Trash))
		SetEmitters(workspace, [&](std::vector<ParticleEmitter>& all) { all.erase(all.begin() + at); });
	EndPopupMenu();
}

bool EffectPanel::DrawHead(const std::string& key, const std::string& title, const char* note,
	const std::string& remark, float depth, float reservedAtRight, bool isFaint)
{
	// Lists are unfolded at first, and modules are not: one wants to see which there are.
	const bool isModule = depth > 0;
	std::set<std::string>& turned = isModule ? m_Unfolded : m_Folded;
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	ImDrawList* list = window->DrawList;
	const float left = window->InnerRect.Min.x, right = window->InnerRect.Max.x, height = Pixels(RowPoints),
				x = left + Pixels(6) + depth * Pixels(14);
	const ImVec2 at(left, ImGui::GetCursorScreenPos().y);
	ImGui::SetCursorScreenPos(at);
	if (ImGui::InvisibleButton(key.c_str(), {right - left - reservedAtRight, height}) && !turned.erase(key))
		turned.insert(key);
	NameItem(ImGui::GetItemID(), key.c_str());
	const bool isHovered = ImGui::IsItemHovered(), isOpen = turned.contains(key) == isModule;
	if (isHovered && ImGui::IsMouseReleased(1))
		ImGui::OpenPopup("module");
	Hint(note);
	if (isHovered)
		list->AddRectFilled(at, {right, at.y + height}, s_Colors.Hover);
	list->AddRectFilled({left, at.y + height - 1}, {right, at.y + height}, s_Colors.Line);
	DrawIcon(list, isOpen ? Icon::Down : Icon::Right, {x, at.y + std::floor((height - Pixels(10)) / 2)}, Pixels(10),
		s_Colors.Dim);
	const float end = right - reservedAtRight - Pixels(8), from = std::max(x + Pixels(80), end - TextWidth(remark));
	if (!isModule)
		PushFace(Face::Strong);
	TextIn(list, {x + Pixels(14), at.y}, {from - Pixels(6), at.y + height}, title,
		isFaint     ? s_Colors.Faint
		: isHovered ? s_Colors.Bright
					: s_Colors.Text);
	if (!isModule)
		PopFace();
	TextIn(list, {from, at.y}, {end + 1, at.y + height}, remark, s_Colors.Dim);
	ImGui::SetCursorScreenPos({left, at.y + height});
	return isOpen;
}

void EffectPanel::DrawStack(Workspace& workspace, size_t emitter, const Stack& stack)
{
	ImGui::PushID(stack.Field);
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float right = window->InnerRect.Max.x, button = Pixels(26);
	const std::string key = std::format("emitter {} {}", emitter, stack.Field);
	const bool isOpen = DrawHead(key, stack.Title, stack.Note, "", 0, button + Pixels(4), false);
	const ImVec2 below = ImGui::GetCursorScreenPos();
	ImGui::SetCursorScreenPos({right - button - Pixels(2), at.y + Pixels(1)});
	if (Button(std::format("##add {}", key).c_str(), Icon::Plus, {.Width = button, .IconSize = 14}, "Add a module"))
		ImGui::OpenPopup("modules");
	const bool isStart = std::string_view(stack.Field) == "Start";
	if (BeginPopupMenu("modules", {right - Pixels(220), at.y + Pixels(RowPoints)}))
	{
		const char* group = "";
		for (size_t i = 0; i < static_cast<size_t>(ParticleModuleKind::Count); i++)
		{
			const ParticleModuleInfo& info = InfoOf(static_cast<ParticleModuleKind>(i));
			if (!(isStart ? info.IsForStart : info.IsForUpdate))
				continue;
			if (std::string_view(group) != info.Group)
				MenuHeading(group = info.Group);
			if (MenuItem(info.Name))
			{
				SetList(workspace, emitter, stack,
					[&](std::vector<ParticleModule>& all) { all.push_back(MakeParticleModule(info.Kind)); });
				m_Folded.erase(key);
				m_ToShow = std::format("{} {}", key, stack.List.size());
				m_Unfolded.insert(m_ToShow);
			}
			Hint(info.Note);
		}
		EndPopupMenu();
	}
	ImGui::SetCursorScreenPos(below);
	for (size_t i = 0; isOpen && i < stack.List.size(); i++)
		DrawModule(workspace, emitter, stack, i);
	ImGui::PopID();
}

void EffectPanel::DrawModule(Workspace& workspace, size_t emitter, const Stack& stack, size_t index)
{
	const ParticleModule& module = stack.List[index];
	const ParticleModuleInfo& info = InfoOf(module.Kind);
	AnyValue& values = m_Values.emplace_back(*info.Values);
	AnyValue& standard = m_Values.emplace_back(*info.Values);
	if (!FromJson(*info.Values, values.Data(), module.Values, info.Name)) // It was read, so it is good.
		return;
	ImGui::PushID(static_cast<int>(index));
	const std::string key = std::format("emitter {} {} {}", emitter, stack.Field, index);
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float right = ImGui::GetCurrentWindow()->InnerRect.Max.x, button = Pixels(24);
	if (m_ToShow == key)
	{
		ImGui::SetScrollHereY(0.3f);
		m_ToShow.clear();
	}
	const bool isOpen = DrawHead(key, info.Name, info.Note, module.IsOn ? RemarkOf(*info.Values, values.Data()) : "off",
		1, 2 * button + Pixels(4), !module.IsOn);
	const ImVec2 below = ImGui::GetCursorScreenPos();
	const std::string path = std::format("Emitters[{}].{}[{}]", emitter, stack.Field, index);
	ImGui::SetCursorScreenPos({right - 2 * button - Pixels(2), at.y + Pixels(1)});
	if (Button(std::format("##{} on", key).c_str(), module.IsOn ? Icon::Eye : Icon::EyeOff,
			{.Width = button, .IconSize = 13, .IconColor = s_Colors.Dim}, module.IsOn ? "Leave it out" : "Do it"))
		Set(workspace, Json::MakeObject({{path + ".IsOn", !module.IsOn}}));
	ImGui::SetCursorScreenPos({right - button - Pixels(2), at.y + Pixels(1)});
	if (Button(std::format("##{} menu", key).c_str(), Icon::Dots,
			{.Width = button, .IconSize = 13, .IconColor = s_Colors.Dim}, "Duplicate, move, remove"))
		ImGui::OpenPopup("module");
	DrawModuleMenu(workspace, emitter, stack, index);
	ImGui::SetCursorScreenPos(below);
	if (isOpen)
		m_Rows->Draw(workspace,
			{.Name = key,
				.What = info.Values,
				.Values = {values.Data()},
				.Standard = standard.Data(),
				.Set =
					[&workspace, id = m_Asset, name = m_Effect->Emitters[emitter].Name, list = std::string(stack.Field),
						index](const PropertyChange& change)
				{
					if (!change.Values.AsObject().empty())
						workspace.Run("Particles.SetModule",
							Json::MakeObject({{"Effect", id.ToText()}, {"Emitter", name}, {"In", list},
								{"Index", static_cast<int64_t>(index)}, {"Values", change.Values}}),
							{.MergeKey = workspace.DragKey()});
					if (change.IsDone)
						workspace.EndDrag();
				},
				.Depth = 2,
				.Effect = m_Effect.get()},
			{});
	ImGui::PopID();
}

void EffectPanel::DrawModuleMenu(Workspace& workspace, size_t emitter, const Stack& stack, size_t index)
{
	if (!BeginContextMenu("module"))
		return;
	const auto at = static_cast<ptrdiff_t>(index);
	const auto change = [&](const std::function<void(std::vector<ParticleModule>&)>& what)
	{
		SetList(workspace, emitter, stack, what);
		// Which are unfolded is known by their places, which are others now.
		const std::string list = std::format("emitter {} {} ", emitter, stack.Field);
		std::erase_if(m_Unfolded, [&](const std::string& key) { return key.starts_with(list); });
	};
	if (MenuItem("Duplicate", Icon::Duplicate))
		change(
			[&](std::vector<ParticleModule>& all)
			{
				ParticleModule copy = all[index];
				all.insert(all.begin() + at + 1, std::move(copy));
			});
	if (MenuItem("Move Up", Icon::Up, nullptr, false, index > 0))
		change([&](std::vector<ParticleModule>& all) { std::iter_swap(all.begin() + at, all.begin() + at - 1); });
	if (MenuItem("Move Down", Icon::Down, nullptr, false, index + 1 < stack.List.size()))
		change([&](std::vector<ParticleModule>& all) { std::iter_swap(all.begin() + at, all.begin() + at + 1); });
	if (MenuItem("Remove", Icon::Trash))
		change([&](std::vector<ParticleModule>& all) { all.erase(all.begin() + at); });
	EndPopupMenu();
}

} // namespace Engine::Editor::Ui
