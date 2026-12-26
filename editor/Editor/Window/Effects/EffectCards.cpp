// The middle of the page VFX: a card for each emitter, with the modules of its two lists in the order in which they are
// done. They are dragged along a list, to another emitter, or with Alt to make a copy.
#include "Editor/Window/CanvasLook.h"
#include "Editor/Window/Effects/EffectsPanel.h"
#include "Editor/Window/ItemBook.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float s_CardWidth = 224, s_Gap = 8, s_Head = 28, s_Remark = 22, s_ListHead = 24, s_Row = 24, s_Eye = 24;
constexpr const char *s_ModulePayload = "particle module", *s_EmitterPayload = "particle emitter";

std::string NumberOf(const ParticleNumber& number, std::string_view unit)
{
	switch (number.Kind)
	{
	case ParticleValueKind::Constant:
		return std::format("{:.4g}{}", number.Value, unit);
	case ParticleValueKind::Random:
		return std::format("{:.4g} to {:.4g}{}", number.Value, number.Most, unit);
	case ParticleValueKind::Curve:
		return "Curve";
	case ParticleValueKind::Parameter:
		return number.Parameter.empty() ? "Parameter" : number.Parameter;
	}
	return {};
}

// "20 a second, again and again"
std::string RemarkOf(const ParticleEmitter& emitter)
{
	int atOnce = 0;
	for (const ParticleBurst& burst : emitter.Bursts)
		atOnce += burst.Count * burst.Times;
	const bool hasRate = emitter.Rate.Kind != ParticleValueKind::Constant || emitter.Rate.Value > 0;
	std::string made = hasRate || atOnce == 0 ? NumberOf(emitter.Rate, " a second") : "";
	if (atOnce > 0)
		made += std::format("{}{} at once", made.empty() ? "" : ", ", atOnce);
	return made + (emitter.Loops ? ", again and again" : std::format(", for {:.4g} s", emitter.Duration));
}

std::string UnitAfter(const Field& field)
{
	const std::string unit = field.Unit.starts_with("degrees") ? "\xC2\xB0" + field.Unit.substr(7) : field.Unit;
	return unit.empty() || unit.starts_with("\xC2\xB0") ? unit : " " + unit;
}

std::string VectorOf(const ParticleVector& vector, std::string_view unit)
{
	switch (vector.Kind)
	{
	case ParticleValueKind::Constant:
		return std::format("{:.3g}, {:.3g}, {:.3g}{}", vector.Value.x, vector.Value.y, vector.Value.z, unit);
	case ParticleValueKind::Random:
		return "Random";
	case ParticleValueKind::Curve:
		return "Curve";
	case ParticleValueKind::Parameter:
		return vector.Parameter.empty() ? "Parameter" : vector.Parameter;
	}
	return {};
}

// What a module says beside its name: its first value, in words or as the band or the lines of a curve.
struct Remark
{
	std::string Text;
	std::optional<AnyValue> Drawn = {};
};

Remark RemarkOf(const ParticleModule& module)
{
	const ParticleModuleInfo& info = InfoOf(module.Kind);
	const Type& type = *info.Values;
	AnyValue values(type);
	Remark remark;
	if (!FromJson(type, values.Data(), module.Values, info.Name))
		return remark;
	for (const Field& field : type.Fields)
	{
		const void* value = static_cast<const char*>(values.Data()) + field.Offset;
		if (!Counts(type, field, value) && !field.GoesWith.empty())
			continue;
		if (field.ValueType == &TypeOf<ParticleNumber>())
		{
			const auto& number = *static_cast<const ParticleNumber*>(value);
			remark.Text = NumberOf(number, UnitAfter(field));
			if (number.Kind == ParticleValueKind::Curve)
				remark.Drawn.emplace(*field.ValueType, value);
		}
		else if (field.ValueType == &TypeOf<ParticleVector>())
		{
			const auto& vector = *static_cast<const ParticleVector*>(value);
			remark.Text = VectorOf(vector, UnitAfter(field));
			if (vector.Kind == ParticleValueKind::Curve)
				remark.Drawn.emplace(*field.ValueType, value);
		}
		else if (field.ValueType == &TypeOf<ParticleColor>())
		{
			ParticleColor color = *static_cast<const ParticleColor*>(value);
			if (color.Kind == ParticleValueKind::Parameter)
				remark.Text = color.Parameter.empty() ? "Parameter" : color.Parameter;
			else
			{
				if (color.Kind == ParticleValueKind::Constant)
					color.Keys = {{0, color.Value}};
				else if (color.Kind == ParticleValueKind::Random)
					color.Keys = {{0.5f, color.Value}, {0.5f, color.Most}};
				remark.Drawn.emplace(*field.ValueType, &color);
			}
		}
		else if (field.ValueType->Kind == TypeKind::Enum)
			remark.Text = WordsOf(ToJson(*field.ValueType, value).AsString());
		break;
	}
	return remark;
}

} // namespace

float EffectsPanel::HeightOfCard(const ParticleEmitter& emitter) const
{
	return Pixels(s_Head) + Pixels(s_Remark) + 2 * Pixels(s_ListHead) +
		   static_cast<float>(emitter.Start.size() + emitter.Update.size()) * Pixels(s_Row) + Pixels(4) +
		   Pixels(s_Row) + Pixels(5);
}

void EffectsPanel::DrawCards(ImVec2 size)
{
	ImGui::PushStyleColor(ImGuiCol_ChildBg, s_CanvasGround);
	const bool isSeen =
		ImGui::BeginChild("emitters", size, 0, ImGuiWindowFlags_NoNavInputs | ImGuiWindowFlags_HorizontalScrollbar);
	ImGui::PopStyleColor();
	if (!isSeen)
	{
		ImGui::EndChild();
		return;
	}
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const ImVec2 begin = ImGui::GetCursorScreenPos();
	const float gap = Pixels(s_Gap), width = Pixels(s_CardWidth), top = begin.y + gap,
				high = std::max(ImGui::GetContentRegionAvail().y - 2 * gap, Pixels(80));
	const size_t count = m_Effect ? m_Effect->Emitters.size() : 0; // None: the page is empty.
	// They move along with the cards.
	if (const CanvasSettings& settings = m_Workspace.Settings().Canvas; settings.Grid)
		DrawDots(window->DrawList,
			{window->InnerRect.Min, window->InnerRect.Max,
				{ImGui::GetScrollX() / ThemeScale(), ImGui::GetScrollY() / ThemeScale()}, ThemeScale()},
			settings.Step);

	// On the ground itself. The cards lie on top of it.
	const bool isOver = ImGui::IsWindowHovered();
	float x = begin.x + gap;
	if (std::exchange(m_HasToShow, false) && m_Effect && m_Chosen.What != Part::Effect)
	{
		const float left = x + static_cast<float>(m_Chosen.Emitter) * (width + gap) - window->InnerRect.Min.x,
					room = window->InnerRect.GetWidth();
		if (left < gap)
			ImGui::SetScrollX(ImGui::GetScrollX() + left - gap);
		else if (left + width + gap > room)
			ImGui::SetScrollX(ImGui::GetScrollX() + std::min(left + width + gap - room, left - gap));
	}
	bool hasWheel = false;
	for (size_t i = 0; i < count; i++)
	{
		ImGui::SetCursorScreenPos({x, top});
		const float needed = HeightOfCard(m_Effect->Emitters[i]);
		DrawCard(i, {width, std::min(high, needed)});
		hasWheel |= needed > high && ImGui::IsMouseHoveringRect({x, top}, {x + width, top + high});
		x += width + gap;
	}
	const float side = Pixels(36);
	ImGui::SetCursorScreenPos({x, top});
	if (Button("##another emitter", Icon::Plus, {.IsEnabled = CanAdd(), .IsFlat = false, .Width = side, .Height = side},
			"Another source of particles", "Shift+A"))
		Open(Menu::AddEmitter, {x, top + side + Pixels(2)});
	ImGui::SetCursorScreenPos({x + side + gap, top});
	ImGui::Dummy({0, 0});
	AcceptEmitter({begin.x, top}, {std::max(x, window->InnerRect.Max.x), top + high}, begin.x + gap);

	if (isOver && !ImGui::IsAnyItemHovered())
	{
		if (ImGui::IsMouseClicked(0))
			Choose({});
		if (ImGui::IsMouseReleased(1))
			Open(Menu::Ground, ImGui::GetIO().MousePos);
	}
	// Sideways, unless the card below the mouse has something to turn itself.
	if (const float wheel = ImGui::GetIO().MouseWheel; wheel != 0 && !hasWheel && !ImGui::GetIO().KeyCtrl &&
													   !ImGui::GetIO().KeyShift &&
													   ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows))
		ImGui::SetScrollX(ImGui::GetScrollX() - wheel * Pixels(80));
	ImGui::EndChild();
}

void EffectsPanel::DrawCard(size_t index, ImVec2 size)
{
	const ParticleEmitter& emitter = m_Effect->Emitters[index];
	const ImVec2 at = ImGui::GetCursorScreenPos(), end(at.x + size.x, at.y + size.y);
	const bool isChosen = m_Chosen.What != Part::Effect && m_Chosen.Emitter == index;
	ImDrawList* list = ImGui::GetWindowDrawList();
	const float round = Pixels(5), head = Pixels(s_Head), remark = Pixels(s_Remark);
	list->AddRectFilled(at, end, s_Colors.Panel, round);
	ImGui::PushID(static_cast<int>(index));
	DrawCardHead(index, size.x);
	TextIn(list, {at.x + Pixels(10), at.y + head}, {end.x - Pixels(6), at.y + head + remark}, RemarkOf(emitter),
		s_Colors.Dim);
	ImGui::SetCursorScreenPos({at.x + 1, at.y + head + remark});
	ImGui::PushStyleColor(ImGuiCol_ChildBg, 0);
	ImGui::BeginChild("modules", {size.x - 2, size.y - head - remark - Pixels(4)}, 0, ImGuiWindowFlags_NoNavInputs);
	ImGui::PopStyleColor();
	DrawList(index, Part::Start);
	DrawList(index, Part::Update);
	DrawLook(index);
	ImGui::EndChild();
	ImGui::PopID();
	list->AddRect(at, end, isChosen ? s_Colors.Accent : s_Colors.Edge, round, Pixels(isChosen ? 1.5f : 1.0f));
}

void EffectsPanel::DrawCardHead(size_t index, float width)
{
	const ParticleEmitter& emitter = m_Effect->Emitters[index];
	const ImVec2 at = ImGui::GetCursorScreenPos();
	ImDrawList* list = ImGui::GetWindowDrawList();
	const float height = Pixels(s_Head), round = Pixels(5), eye = Pixels(s_Eye), y = at.y + Pixels(1);
	const Choice self{.What = Part::Emitter, .Emitter = index};
	const std::string key = std::format("emitter {}", index);
	if (m_Renamed == index)
	{
		DrawNameField(index, width);
		return;
	}
	ImGui::InvisibleButton(key.c_str(), {width - 2 * eye - Pixels(4), height});
	NameItem(ImGui::GetItemID(), key.c_str());
	const bool isHovered = ImGui::IsItemHovered(), isItself = m_Chosen == self;
	if (ImGui::IsItemClicked(0))
		Choose(self);
	if (isHovered && ImGui::IsMouseReleased(1))
	{
		Choose(self);
		Open(Menu::Emitter, ImGui::GetIO().MousePos);
	}
	if (isHovered && ImGui::IsMouseDoubleClicked(0) && CanEdit())
		Rename(index);
	Hint("Drag it to another place, with Alt a copy. Double-click: another name");
	if (CanEdit() && ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoDisableHover))
	{
		ImGui::SetDragDropPayload(s_EmitterPayload, &index, sizeof(index));
		ImGui::TextUnformatted(emitter.Name.c_str());
		ImGui::EndDragDropSource();
	}
	const ImU32 body = isItself    ? m_Workspace.InUse == PanelId::Effects ? s_Colors.Selected : s_Colors.SelectedDim
					   : isHovered ? s_Colors.HeaderHot
								   : s_Colors.Header;
	list->AddRectFilled(at, {at.x + width, at.y + height}, body, round, ImDrawFlags_RoundTop);
	DrawIconIn(list, Icon::Effect, {at.x + Pixels(6), at.y}, {at.x + Pixels(26), at.y + height}, 15,
		emitter.IsOn ? s_Colors.Text : s_Colors.Faint);
	PushFace(Face::Strong);
	TextIn(list, {at.x + Pixels(30), at.y}, {at.x + width - 2 * eye - Pixels(6), at.y + height}, emitter.Name,
		emitter.IsOn ? s_Colors.Bright : s_Colors.Faint);
	PopFace();
	const float right = at.x + width - Pixels(3);
	ImGui::SetCursorScreenPos({right - 2 * eye, y});
	if (Button(std::format("##{} on", key).c_str(), emitter.IsOn ? Icon::Eye : Icon::EyeOff,
			{.IsEnabled = CanEdit(), .Width = eye, .IconSize = 14, .IconColor = s_Colors.Dim},
			emitter.IsOn ? "Leave it out" : "Show it"))
		Switch(self);
	ImGui::SetCursorScreenPos({right - eye, y});
	if (Button(std::format("##{} menu", key).c_str(), Icon::Dots,
			{.Width = eye, .IconSize = 14, .IconColor = s_Colors.Dim}, "Duplicate, copy, move, delete"))
	{
		Choose(self);
		Open(Menu::Emitter, {right - eye, at.y + height + Pixels(2)});
	}
}

void EffectsPanel::DrawNameField(size_t index, float width)
{
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const std::string before = m_Effect->Emitters[index].Name;
	ImGui::GetWindowDrawList()->AddRectFilled(
		at, {at.x + width, at.y + Pixels(s_Head)}, s_Colors.Header, Pixels(5), ImDrawFlags_RoundTop);
	ImGui::SetCursorScreenPos({at.x + Pixels(3), at.y + std::floor((Pixels(s_Head) - FieldHeight()) / 2)});
	if (m_StartsName && !ImGui::IsMouseDown(0)) // The click that asked for it is over.
	{
		ImGui::SetKeyboardFocusHere();
		m_StartsName = false;
		m_NamePictures = 0;
	}
	const Edit edit = TextField("##emitter name", m_NewName, width - Pixels(6));
	const bool hasEnded = ImGui::IsItemDeactivated(), isActive = ImGui::IsItemActive();
	if (edit.IsDone && !m_NewName.empty() && m_NewName != before)
		Set(Json::MakeObject({{std::format("Emitters[{}].Name", index), m_NewName}}));
	if (hasEnded || (!m_StartsName && !isActive && ++m_NamePictures > 4))
		m_Renamed.reset();
}

void EffectsPanel::DrawList(size_t emitter, Part list)
{
	const std::vector<ParticleModule>& modules = ListOf(m_Effect->Emitters[emitter], list);
	const ListText& text = TextOfList(list);
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float right = window->InnerRect.Max.x, height = Pixels(s_ListHead), eye = Pixels(s_Eye);
	const std::string key = std::format("emitter {} {}", emitter, text.Field);
	ImGui::PushID(text.Field);
	ImGui::InvisibleButton(key.c_str(), {right - at.x - eye - Pixels(4), height});
	NameItem(ImGui::GetItemID(), key.c_str());
	Hint(text.Note);
	window->DrawList->AddRectFilled({at.x, at.y}, {right, at.y + 1}, s_Colors.Line);
	PushFace(Face::Strong, 14);
	TextIn(
		window->DrawList, {at.x + Pixels(9), at.y}, {right - eye - Pixels(4), at.y + height}, text.Title, s_Colors.Dim);
	PopFace();
	ImGui::SetCursorScreenPos({right - eye - Pixels(2), at.y + 1});
	if (Button(std::format("##add {}", key).c_str(), Icon::Plus,
			{.IsEnabled = CanEdit(), .Width = eye, .Height = height - 1, .IconSize = 13, .IconColor = s_Colors.Dim},
			"Add a module"))
	{
		m_AddTo = {list, emitter, modules.size()};
		Open(Menu::AddModule, {right - eye - Pixels(2), at.y + height + Pixels(1)});
	}
	ImGui::SetCursorScreenPos({at.x, at.y + height});
	for (size_t i = 0; i < modules.size(); i++)
		DrawModule(emitter, list, i);
	AcceptModule(emitter, list, at, at.y + height);
	ImGui::SetCursorScreenPos({at.x, at.y + height + static_cast<float>(modules.size()) * Pixels(s_Row)});
	ImGui::PopID();
}

bool EffectsPanel::DrawRow(const std::string& key, const Choice& choice, std::string_view title,
	std::string_view remark, std::string_view note, bool isOff, float reservedAtRight)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	ImDrawList* list = window->DrawList;
	const ImVec2 at = ImGui::GetCursorScreenPos(), end(window->InnerRect.Max.x, at.y + Pixels(s_Row));
	ImGui::InvisibleButton(key.c_str(), {end.x - at.x - reservedAtRight, end.y - at.y});
	NameItem(ImGui::GetItemID(), key.c_str());
	// The eye belongs to the row as well.
	const bool isHovered = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(at, end),
			   isClicked = ImGui::IsItemClicked(0);
	if (isClicked)
		Choose(choice);
	if (m_Chosen == choice)
		DrawSelectedRow(list, at, end, m_Workspace.InUse == PanelId::Effects);
	else if (isHovered)
		list->AddRectFilled(at, end, s_Colors.Hover);
	Hint(note);
	const float right = end.x - reservedAtRight - Pixels(4),
				from = std::max(at.x + Pixels(84), right - TextWidth(remark));
	TextIn(list, {at.x + Pixels(17), at.y}, {from - Pixels(6), end.y}, title,
		isOff                             ? s_Colors.Faint
		: isHovered || m_Chosen == choice ? s_Colors.Bright
										  : s_Colors.Text);
	TextIn(list, {from, at.y}, {right + 1, end.y}, remark, s_Colors.Dim);
	return isClicked;
}

void EffectsPanel::DrawModule(size_t emitter, Part list, size_t index)
{
	const ParticleModule& module = ListOf(m_Effect->Emitters[emitter], list)[index];
	const ParticleModuleInfo& info = InfoOf(module.Kind);
	const Choice self{list, emitter, index};
	const std::string key = std::format("emitter {} {} {}", emitter, TextOfList(list).Field, index);
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float right = ImGui::GetCurrentWindow()->InnerRect.Max.x, eye = Pixels(s_Eye);
	const Remark remark = module.IsOn ? RemarkOf(module) : Remark{.Text = "off"};
	DrawRow(key, self, info.Name, remark.Drawn ? std::string() : remark.Text, info.Note, !module.IsOn, eye);
	const bool isHovered = ImGui::IsItemHovered();
	if (remark.Drawn)
	{
		const float end = right - eye - Pixels(4);
		DrawParticleCurve(ImGui::GetWindowDrawList(), remark.Drawn->GetType(), remark.Drawn->Data(),
			{end - Pixels(76), at.y + Pixels(5)}, {end, at.y + Pixels(s_Row) - Pixels(5)});
	}
	if (isHovered && ImGui::IsMouseReleased(1))
	{
		Choose(self);
		Open(Menu::Module, ImGui::GetIO().MousePos);
	}
	if (CanEdit() && ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoDisableHover))
	{
		ImGui::SetDragDropPayload(s_ModulePayload, &self, sizeof(self));
		ImGui::TextUnformatted(info.Name);
		ImGui::EndDragDropSource();
	}
	ImGui::SetCursorScreenPos({right - eye - Pixels(2), at.y});
	if (Button(std::format("##{} on", key).c_str(), module.IsOn ? Icon::Eye : Icon::EyeOff,
			{.IsEnabled = CanEdit(),
				.Width = eye,
				.Height = Pixels(s_Row),
				.IconSize = 13,
				.IconColor = module.IsOn ? s_Colors.Faint : s_Colors.Text},
			module.IsOn ? "Leave it out" : "Do it"))
		Switch(self);
	ImGui::SetCursorScreenPos({at.x, at.y + Pixels(s_Row)});
}

void EffectsPanel::DrawLook(size_t emitter)
{
	const ParticleLook& look = m_Effect->Emitters[emitter].Look;
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const ImVec2 at = ImGui::GetCursorScreenPos();
	window->DrawList->AddRectFilled(
		{at.x, at.y + Pixels(1)}, {window->InnerRect.Max.x, at.y + Pixels(1) + 1}, s_Colors.Line);
	ImGui::SetCursorScreenPos({at.x, at.y + Pixels(4)});
	DrawRow(std::format("emitter {} look", emitter), {.What = Part::Look, .Emitter = emitter}, "What It Looks Like",
		look.Kind == ParticleDrawKind::Mesh ? "Mesh" : "Sprite",
		"The picture or the mesh that each particle is drawn with", false, Pixels(4));
	ImGui::Dummy({0, 0});
}

// --- what is dropped ---

void EffectsPanel::AcceptModule(size_t emitter, Part list, ImVec2 low, float rows)
{
	const ImGuiPayload* payload = ImGui::GetDragDropPayload();
	if (!payload || !payload->IsDataType(s_ModulePayload) || !CanEdit())
		return;
	const Choice held = *static_cast<const Choice*>(payload->Data);
	// Somebody else may have changed the effect meanwhile.
	const std::vector<ParticleEmitter>& all = m_Effect->Emitters;
	if (held.Emitter >= all.size() || held.Module >= ListOf(all[held.Emitter], held.What).size() ||
		!Fits(InfoOf(ListOf(all[held.Emitter], held.What)[held.Module].Kind), list))
		return;
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const size_t count = ListOf(all[emitter], list).size();
	const float row = Pixels(s_Row), end = rows + static_cast<float>(count) * row;
	ImRect place({low.x, low.y}, {window->InnerRect.Max.x, end + Pixels(2)});
	place.ClipWith(window->InnerRect);
	if (place.IsInverted() || !ImGui::BeginDragDropTargetCustom(place, ImGui::GetID("modules")))
		return;
	const float along = std::round((ImGui::GetIO().MousePos.y - rows) / row);
	const auto index = static_cast<size_t>(std::clamp(along, 0.0f, static_cast<float>(count)));
	if (const ImGuiPayload* dropped = ImGui::AcceptDragDropPayload(
			s_ModulePayload, ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect))
	{
		const float y = std::min(rows + static_cast<float>(index) * row, end);
		window->DrawList->AddRectFilled({low.x + Pixels(3), y - Pixels(1)},
			{window->InnerRect.Max.x - Pixels(3), y + Pixels(1)}, s_Colors.AccentHot);
		if (dropped->IsDelivery())
			MoveModule(held, {list, emitter, index}, ImGui::GetIO().KeyAlt);
	}
	ImGui::EndDragDropTarget();
}

void EffectsPanel::AcceptEmitter(ImVec2 low, ImVec2 high, float left)
{
	const ImGuiPayload* payload = ImGui::GetDragDropPayload();
	if (!payload || !payload->IsDataType(s_EmitterPayload) || !CanEdit())
		return;
	const size_t held = *static_cast<const size_t*>(payload->Data), count = m_Effect->Emitters.size();
	ImRect place(low, high);
	place.ClipWith(ImGui::GetCurrentWindow()->InnerRect);
	if (held >= count || place.IsInverted() || !ImGui::BeginDragDropTargetCustom(place, ImGui::GetID("emitters")))
		return;
	const float gap = Pixels(s_Gap), each = Pixels(s_CardWidth) + gap,
				along = std::round((ImGui::GetIO().MousePos.x - left) / each);
	const auto index = static_cast<size_t>(std::clamp(along, 0.0f, static_cast<float>(count)));
	if (const ImGuiPayload* dropped = ImGui::AcceptDragDropPayload(
			s_EmitterPayload, ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect))
	{
		const float x = left + static_cast<float>(index) * each - gap / 2;
		ImGui::GetWindowDrawList()->AddRectFilled({x - Pixels(1), low.y}, {x + Pixels(1), high.y}, s_Colors.AccentHot);
		if (dropped->IsDelivery())
			MoveEmitter(held, index, ImGui::GetIO().KeyAlt);
	}
	ImGui::EndDragDropTarget();
}

} // namespace Engine::Editor::Ui
