#include "Editor/Window/Animation/ParameterBox.h"

#include "Editor/Window/Animation/AnimationWidgets.h"
#include "Editor/Window/Animation/GraphLook.h"
#include "Editor/Window/ItemBook.h"
#include "Engine/Core/Text.h"

#include <imgui_internal.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float s_HeadHeight = 28, s_RowHeight = 27; // Points.

} // namespace

std::optional<std::string> AcceptParameter()
{
	const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(s_ParameterPayload);
	return payload ? std::optional(
						 std::string(static_cast<const char*>(payload->Data), static_cast<size_t>(payload->DataSize)))
				   : std::nullopt;
}

ImU32 ColorOf(ParameterKind kind)
{
	return ColorOf(SortOf(kind));
}

Icon IconOf(ParameterKind kind)
{
	return kind == ParameterKind::Number   ? Icon::Ruler
		   : kind == ParameterKind::Switch ? Icon::Check
		   : kind == ParameterKind::Vec3   ? Icon::Axes
		   : kind == ParameterKind::Quat   ? Icon::Rotate
										   : Icon::Target;
}

void DrawValueNow(GraphDesk& desk, const GraphParameter& parameter, const std::string& id, float width)
{
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float now = desk.ValueOf(parameter);
	if (parameter.Kind == ParameterKind::Number)
	{
		double value = double(now);
		NumberLook look{.HasBar = parameter.HasLimits(), .Unit = parameter.Unit.c_str()};
		if (parameter.HasLimits())
		{
			look.Low = double(parameter.Min);
			look.High = double(parameter.Max);
		}
		else
			look.Step = 0.01;
		if (NumberField(("##" + id).c_str(), value, look, width))
			desk.SetValue(parameter, float(value));
		return;
	}
	if (parameter.Kind == ParameterKind::Vec3)
	{
		vec3 value = desk.Vec3Of(parameter);
		if (Vec3Field(id, value, width))
			desk.SetVec3(parameter, value);
		return;
	}
	if (parameter.Kind == ParameterKind::Quat)
	{
		quat value = desk.QuatOf(parameter);
		if (QuatField(id, value, width))
			desk.SetQuat(parameter, value);
		return;
	}
	if (parameter.Kind == ParameterKind::Switch)
	{
		bool isOn = now > 0.5f;
		if (CheckBox(("##" + id).c_str(), isOn))
			desk.SetValue(parameter, isOn ? 1.0f : 0.0f);
		TextIn(ImGui::GetWindowDrawList(), {at.x + Pixels(25), at.y}, {at.x + width, at.y + FieldHeight()},
			isOn ? "On" : "Off", s_Colors.Dim);
		return;
	}
	// It is off again before anybody could see it.
	if (Button(std::format("Trigger###{}", id).c_str(), Icon::None,
			{.IsOn = desk.WasFired(parameter.Name), .IsFlat = false, .Width = width}))
		desk.SetValue(parameter, 1);
	NameItem(ImGui::GetItemID(), id.c_str());
}

void ParameterBox::Rename(const std::string& parameter)
{
	m_Renamed = m_NewName = parameter;
	m_IsTyping = false;
}

float ParameterBox::Height(float most, bool isOpen) const
{
	const float head = Pixels(s_HeadHeight), row = Pixels(s_RowHeight);
	float rows = m_Desk.Graph.Parameters.empty() ? row : 0;
	for (const GraphParameter& parameter : m_Desk.Graph.Parameters)
		rows += IsThreeNumbers(SortOf(parameter.Kind)) ? 2 * row : row;
	return isOpen ? std::min(head + rows + Pixels(5), std::max(head, most)) : head;
}

void ParameterBox::Draw(ImVec2 at, float width, float most, bool& isOpen)
{
	const std::vector<GraphParameter> all = m_Desk.Graph.Parameters; // A change puts others in their place.
	const float head = Pixels(s_HeadHeight), height = Height(most, isOpen);
	const ImVec2 end(at.x + width, at.y + height);
	ImGui::SetCursorScreenPos(at);
	if (!ImGui::BeginChild(
			"parameters", {width, height}, 0, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
	{
		ImGui::EndChild();
		return;
	}
	ImDrawList* list = ImGui::GetWindowDrawList();
	list->AddRectFilled(at, end, Fade(s_Colors.Panel, 0.96f), Pixels(4)); // Else it would lie under the nodes.

	ImGui::SetCursorScreenPos(at);
	if (ImGui::InvisibleButton("fold parameters", {width - Pixels(30), head}))
		isOpen = !isOpen;
	NameItem(ImGui::GetItemID(), "fold parameters");
	DrawIcon(list, isOpen ? Icon::Down : Icon::Right, {at.x + Pixels(9), at.y + std::floor((head - Pixels(11)) / 2)},
		Pixels(11), ImGui::IsItemHovered() ? s_Colors.Bright : s_Colors.Dim);
	PushFace(Face::Strong);
	TextIn(list, {at.x + Pixels(27), at.y}, {end.x - Pixels(30), at.y + head}, "Parameters", s_Colors.Bright);
	PopFace();
	DrawNewMenu({end.x - Pixels(29), at.y + Pixels(2)}, isOpen);

	if (height > head)
	{
		ImGui::SetCursorScreenPos({at.x, at.y + head});
		if (ImGui::BeginChild("parameter rows", {width, height - head}))
		{
			const float inside = ImGui::GetContentRegionAvail().x;
			if (all.empty())
			{
				const ImVec2 low = ImGui::GetCursorScreenPos();
				TextIn(ImGui::GetWindowDrawList(), {low.x + Pixels(10), low.y},
					{low.x + inside, low.y + Pixels(s_RowHeight)}, "None yet: + makes one", s_Colors.Dim);
			}
			for (const GraphParameter& parameter : all)
				DrawRow(parameter, inside);
			ImGui::Dummy({0, 0});
		}
		ImGui::EndChild();
	}
	list->AddRect(at, end, s_Colors.Edge, Pixels(4), 1);
	ImGui::EndChild();
}

void ParameterBox::DrawNewMenu(ImVec2 at, bool& isOpen)
{
	ImGui::SetCursorScreenPos(at);
	if (Button("##new parameter", Icon::Plus,
			{.IsEnabled = m_Workspace.IsEditing(), .Width = Pixels(24), .IconSize = 13}, "A new parameter"))
		ImGui::OpenPopup("new parameter");
	if (!BeginPopupMenu("new parameter", {at.x, at.y + FieldHeight() + Pixels(2)}))
		return;
	const auto add = [&](const char* name, ParameterKind kind, const char* hint)
	{
		const bool isPressed = MenuItem(name, IconOf(kind));
		Hint(hint);
		if (!isPressed)
			return;
		isOpen = true;
		if (const std::string made = m_Desk.AddParameter(kind, name); !made.empty())
			Rename(made);
	};
	add("Number", ParameterKind::Number, "How fast it walks, how far it is turned");
	add("Switch", ParameterKind::Switch, "On or off: aiming, crouching");
	add("Trigger", ParameterKind::Trigger, "On for one moment: a jump, a shot");
	add("Vec3", ParameterKind::Vec3, "Three numbers: a place in the world that a Look At points a joint at");
	add("Quat", ParameterKind::Quat, "A rotation: how a Two Bone IK turns a foot or a hand in the world");
	EndPopupMenu();
}

void ParameterBox::DrawRow(const GraphParameter& parameter, float width)
{
	const bool isThree = IsThreeNumbers(SortOf(parameter.Kind)); // They need the line below the name.
	const float row = Pixels(s_RowHeight), height = isThree ? 2 * row : row,
				control = isThree ? width - Pixels(31) : std::min(Pixels(96), std::floor(width * 0.44f));
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float left = at.x + width - control - Pixels(7),
				y = at.y + (height - row) + std::floor((row - FieldHeight()) / 2);
	ImGui::PushID(parameter.Name.c_str());
	ImGui::GetWindowDrawList()->AddCircleFilled(
		{at.x + Pixels(14), at.y + row / 2}, Pixels(3.5f), ColorOf(parameter.Kind));
	DrawName(parameter, at, isThree ? width : left - at.x);
	const bool wantsMenu = ImGui::IsMouseClicked(ImGuiMouseButton_Right) && ImGui::IsWindowHovered() &&
						   ImGui::IsMouseHoveringRect(at, {at.x + width, at.y + height});
	ImGui::SetCursorScreenPos({left, y});
	DrawValueNow(m_Desk, parameter, parameter.Name, control);
	if (wantsMenu)
		ImGui::OpenPopup("parameter");
	if (BeginContextMenu("parameter"))
	{
		DrawMenu(parameter);
		EndPopupMenu();
	}
	if (std::exchange(m_WantsLimits, false))
		ImGui::OpenPopup("limits");
	if (BeginPopupMenu("limits", {at.x + Pixels(20), at.y + row}))
	{
		DrawLimits(parameter);
		EndPopupMenu();
	}
	ImGui::PopID();
	ImGui::SetCursorScreenPos({at.x, at.y + height});
}

void ParameterBox::DrawName(const GraphParameter& parameter, ImVec2 at, float width)
{
	const float row = Pixels(s_RowHeight);
	if (m_Renamed == parameter.Name && m_Workspace.IsEditing())
	{
		ImGui::SetCursorScreenPos({at.x + Pixels(22), at.y + std::floor((row - FieldHeight()) / 2)});
		if (ImGui::GetActiveID() == ImGui::GetID("##parameter name"))
			m_IsTyping = true;
		else if (!m_IsTyping)
			ImGui::SetKeyboardFocusHere();
		ImGui::SetNextItemWidth(width - Pixels(28));
		const bool isEntered = ImGui::InputText(
			"##parameter name", &m_NewName, ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue);
		if (!isEntered && !(m_IsTyping && !ImGui::IsItemActive()))
			return;
		m_Renamed.clear();
		if (m_NewName != parameter.Name && !m_NewName.empty() && !ImGui::IsKeyPressed(ImGuiKey_Escape, false))
			m_Desk.SetParameter(parameter.Name, Json::MakeObject({{"NewName", m_NewName}}),
				std::format("Rename {} to {}", parameter.Name, m_NewName));
		return;
	}
	ImGui::SetCursorScreenPos(at);
	ImGui::InvisibleButton("name", {std::max(1.0f, width - Pixels(4)), row});
	NameItem(ImGui::GetItemID(), ("parameter " + parameter.Name).c_str());
	const bool isHovered = ImGui::IsItemHovered();
	if (isHovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
		Rename(parameter.Name);
	else if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoHoldToOpenOthers))
	{
		ImGui::SetDragDropPayload(s_ParameterPayload, parameter.Name.data(), parameter.Name.size());
		ImGui::TextUnformatted(parameter.Name.c_str());
		ImGui::EndDragDropSource();
	}
	else
		Hint(std::format("{}\n{}\nDrag it onto {}. Right-click: more", parameter.Name,
			parameter.Kind == ParameterKind::Number   ? "A number"
			: parameter.Kind == ParameterKind::Switch ? "On or off"
			: parameter.Kind == ParameterKind::Vec3   ? "Three numbers, as a place in the world"
			: parameter.Kind == ParameterKind::Quat   ? "A rotation, in degrees around X, Y and Z"
													  : "On for one moment",
			m_DropNote));
	TextIn(ImGui::GetWindowDrawList(), {at.x + Pixels(24), at.y}, {at.x + width - Pixels(6), at.y + row},
		parameter.Name, isHovered ? s_Colors.Bright : s_Colors.Text);
}

void ParameterBox::DrawMenu(const GraphParameter& parameter)
{
	const float now = m_Desk.ValueOf(parameter);
	const bool canEdit = m_Workspace.IsEditing();
	if (MenuItem("Rename", Icon::Rename, nullptr, false, canEdit))
		Rename(parameter.Name);
	if (parameter.Kind == ParameterKind::Vec3)
	{
		const vec3 three = m_Desk.Vec3Of(parameter);
		const bool isOther = three != parameter.StartVec3;
		if (MenuItem("Make This the Start Value", Icon::ToStart, nullptr, false, canEdit && isOther))
			m_Desk.SetParameter(
				parameter.Name, Json::MakeObject({{"StartVec3", ToJson(three)}}), "Start value of " + parameter.Name);
		if (MenuItem("Back to the Start Value", Icon::Reset, nullptr, false, isOther))
			m_Desk.SetVec3(parameter, parameter.StartVec3);
	}
	else if (parameter.Kind == ParameterKind::Quat)
	{
		const quat turn = m_Desk.QuatOf(parameter);
		const bool isOther = turn != parameter.StartQuat;
		if (MenuItem("Make This the Start Value", Icon::ToStart, nullptr, false, canEdit && isOther))
			m_Desk.SetParameter(
				parameter.Name, Json::MakeObject({{"StartQuat", ToJson(turn)}}), "Start value of " + parameter.Name);
		if (MenuItem("Back to the Start Value", Icon::Reset, nullptr, false, isOther))
			m_Desk.SetQuat(parameter, parameter.StartQuat);
	}
	else if (parameter.Kind != ParameterKind::Trigger)
	{
		if (MenuItem("Make This the Start Value", Icon::ToStart, nullptr, false, canEdit && now != parameter.Start))
			m_Desk.SetParameter(parameter.Name, Json::MakeObject({{"Start", now}}), "Start value of " + parameter.Name);
		if (MenuItem("Back to the Start Value", Icon::Reset, nullptr, false, now != parameter.Start))
			m_Desk.SetValue(parameter, parameter.Start);
	}
	if (parameter.Kind == ParameterKind::Number && MenuItem("Limits and Unit", Icon::Ruler, nullptr, false, canEdit))
		m_WantsLimits = true;
	ImGui::Separator();
	const size_t uses = m_Desk.CountUses(parameter.Name);
	const std::string text = uses == 0   ? "Delete"
							 : uses == 1 ? "Delete, Used Once###Delete"
										 : std::format("Delete, Used {} Times###Delete", uses);
	if (MenuItem(text.c_str(), Icon::Trash, nullptr, false, canEdit))
		m_Desk.RemoveParameter(parameter.Name);
}

void ParameterBox::DrawLimits(const GraphParameter& parameter)
{
	const float width = Pixels(196), names = Pixels(72);
	const std::string label = "Limits of " + parameter.Name;
	MenuHeading(parameter.Name.c_str());
	const auto row = [&](const char* name)
	{
		const ImVec2 at = ImGui::GetCursorScreenPos();
		TextIn(ImGui::GetWindowDrawList(), at, {at.x + names, at.y + FieldHeight()}, name, s_Colors.Dim);
		ImGui::SetCursorScreenPos({at.x + names, at.y});
	};
	bool hasLimits = parameter.HasLimits();
	row("Limited");
	if (CheckBox("##limited", hasLimits))
		m_Desk.SetParameter(parameter.Name,
			Json::MakeObject({{"Min", 0}, {"Max", hasLimits ? std::max(1.0f, parameter.Start) : 0.0f}}), label);
	ImGui::BeginDisabled(!hasLimits);
	double low = double(parameter.Min), high = double(parameter.Max);
	row("Smallest");
	const Edit first = NumberField("##smallest", low, {.Step = 0.1}, width - names);
	row("Largest");
	const Edit second = NumberField("##largest", high, {.Step = 0.1}, width - names);
	ImGui::EndDisabled();
	// Without anything between them it would have no limits at all.
	if ((first || second) && low < high)
		m_Desk.SetParameter(parameter.Name, Json::MakeObject({{"Min", low}, {"Max", high}}), label,
			!(first.IsChanged || second.IsChanged) || first.IsDone || second.IsDone);
	std::string unit = parameter.Unit;
	row("Unit");
	if (TextField("##unit", unit, width - names))
		m_Desk.SetParameter(parameter.Name, Json::MakeObject({{"Unit", unit}}), label);
}

} // namespace Engine::Editor::Ui
