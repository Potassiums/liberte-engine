#include "Editor/Window/Modelling/ModellingPanel.h"

#include "Editor/Window/ItemBook.h"
#include "Editor/Window/Widgets.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float SectionPoints = 26, IconPoints = 20, EdgePoints = 6, SettingsPoints = 190;

struct Boxes // How the tools stand, in points.
{
	float Height, Gap, Edge;
	int Across;
	bool HaveNames;
	float All() const // Their height.
	{
		const int rows = (static_cast<int>(s_ToolCount) + Across - 1) / Across;
		return float(rows) * (Height + Gap) - Gap + 2 * Edge;
	}
};

// Two columns with their names; closer together, or only the icons, where they would be cut or had to be scrolled.
Boxes BoxesFor(float width, float room)
{
	float name = 0;
	for (size_t i = 0; i < s_ToolCount; i++)
		name = std::max(name, TextWidth(TextOf(static_cast<ToolId>(i)).Name));
	for (const Boxes& boxes : {Boxes{28, 5, 8, 2, true}, Boxes{24, 3, 6, 2, true}})
		if ((width - Pixels(2 * boxes.Edge + boxes.Gap)) / 2 >= Pixels(2 * EdgePoints + IconPoints + 6) + name &&
			room >= Pixels(SectionPoints + boxes.All() + SettingsPoints))
			return boxes;
	Boxes icons{26, 4, 8, 6, false};
	const float across = (width / Pixels(1) - 2 * icons.Edge + icons.Gap) / (IconPoints + 4 + icons.Gap);
	icons.Across = std::clamp(static_cast<int>(across), 1, icons.Across);
	return icons;
}

// The icon at the left in a box that is a little lighter than the panel, or without its name in the middle.
bool ToolBox(const ToolText& text, ImVec2 size, bool hasName, bool isOn, bool isEnabled, const std::string& note)
{
	ImGuiWindow* window = ImGui::GetCurrentWindow();
	ImDrawList* list = window->DrawList;
	const ImVec2 at = window->DC.CursorPos, end(at.x + size.x, at.y + size.y);
	const bool isPressed = ImGui::InvisibleButton(text.Name, size) && isEnabled,
			   isHovered = ImGui::IsItemHovered() && isEnabled, isHeld = ImGui::IsItemActive() && isEnabled;
	NameItem(ImGui::GetItemID(), text.Name);
	ImU32 body = Fade(s_Colors.Button, isEnabled ? 1.0f : 0.45f);
	if (isOn)
		body = isHovered ? Mixed(s_Colors.Selected, s_Colors.Accent, 0.35f) : s_Colors.Selected;
	else if (isHovered)
		body = isHeld ? s_Colors.ButtonDown : s_Colors.ButtonHot;
	list->AddRectFilled(at, end, body, Pixels(3));
	if (isOn)
		list->AddRect(at, end, Fade(s_Colors.Accent, 0.75f), Pixels(3), 1.0f);
	ImGui::RenderNavCursor({at, end}, ImGui::GetItemID());
	const float glyph = Pixels(IconPoints), beside = at.x + Pixels(EdgePoints) + glyph + Pixels(7);
	const ImU32 ink = Fade(isOn || isHovered ? s_Colors.Bright : s_Colors.Text, isEnabled ? 1.0f : 0.35f);
	DrawIcon(list, text.Look,
		{hasName ? at.x + Pixels(EdgePoints) : at.x + std::floor((size.x - glyph) / 2),
			at.y + std::floor((size.y - glyph) / 2)},
		glyph, ink);
	if (hasName)
		TextIn(list, {beside, at.y}, {end.x - Pixels(3), end.y}, text.Name, ink);
	Hint(std::format("{}\n{}", text.Name, note));
	return isPressed;
}

} // namespace

void ModellingPanel::DrawTools(Modeller& tools, float room)
{
	const Boxes boxes = BoxesFor(ImGui::GetContentRegionAvail().x, room);
	const float gap = Pixels(boxes.Gap), height = Pixels(boxes.Height), edge = Pixels(boxes.Edge),
				heading = Pixels(SectionPoints);
	float all = heading;
	if (m_AreToolsOpen) // In a very low panel it ends between two rows, and is scrolled.
	{
		const float rows = std::floor((std::floor(room * 0.6f) - heading - edge) / (height + gap));
		all += std::min(Pixels(boxes.All()), edge + std::max(rows, 1.0f) * (height + gap) - gap);
	}
	ImGui::BeginChild("tools", {0, all}, 0, ImGuiWindowFlags_NoNavInputs);
	const ToolId named = m_Pointed != ToolId::None ? m_Pointed : tools.InUse();
	Section("Shapes", m_AreToolsOpen, Icon::None, m_AreToolsOpen && !boxes.HaveNames ? TextOf(named).Name : "");
	m_Pointed = ToolId::None;
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const float left = window->InnerRect.Min.x + edge, right = window->InnerRect.Max.x - edge,
				top = ImGui::GetCursorScreenPos().y + edge,
				width = std::floor((right - left - gap * float(boxes.Across - 1)) / float(boxes.Across));
	for (int i = 0; m_AreToolsOpen && i < static_cast<int>(s_ToolCount); i++)
	{
		const ToolId tool = static_cast<ToolId>(i);
		const ToolText& text = TextOf(tool);
		const bool isOn = tools.InUse() == tool;
		const std::string why = isOn ? std::string() : tools.WhyNot(tool);
		ImGui::SetCursorScreenPos(
			{left + float(i % boxes.Across) * (width + gap), top + float(i / boxes.Across) * (height + gap)});
		if (ToolBox(text, {width, height}, boxes.HaveNames, isOn, why.empty(),
				why.empty() ? text.Note : std::format("{}\n{}", text.Note, why)))
			tools.Begin(isOn ? ToolId::None : tool);
		if (ImGui::IsItemHovered())
			m_Pointed = tool;
	}
	ImGui::EndChild();
}

void ModellingPanel::Draw(Workspace& workspace)
{
	Modeller& tools = workspace.ModelTools();
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	// The tools stay where they are while the settings are scrolled.
	DrawTools(tools, ImGui::GetContentRegionAvail().y);
	ImGui::BeginChild("settings", {0, 0}, 0, ImGuiWindowFlags_NoNavInputs);
	if (std::exchange(m_Shown, tools.InUse()) != tools.InUse())
		ImGui::SetScrollY(0); // Each begins with its first.
	m_Rows.Begin(workspace);
	tools.DrawSettings(m_Rows);
	ImGui::Dummy({1, Pixels(12)});
	m_Rows.End();
	ImGui::EndChild();
	ImGui::PopStyleVar();
}

} // namespace Engine::Editor::Ui
