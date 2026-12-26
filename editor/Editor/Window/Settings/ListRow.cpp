#include "Editor/Window/Settings/ListRow.h"

#include "Editor/Window/Widgets.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float s_RowHeight = 30, s_Gap = 4;

} // namespace

ListRow::ListRow(float indent)
	: m_At(ImGui::GetCurrentWindow()->InnerRect.Min.x, ImGui::GetCursorScreenPos().y)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const float height = Pixels(s_RowHeight), right = window->InnerRect.Max.x;
	if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
		ImGui::IsMouseHoveringRect(m_At, {right, m_At.y + height}))
		window->DrawList->AddRectFilled(m_At, {right, m_At.y + height}, s_Colors.Hover);
	window->DrawList->AddRectFilled({m_At.x, m_At.y + height - 1}, {right, m_At.y + height}, s_Colors.Line);
	m_Left = m_At.x + Pixels(6 + indent);
	m_Right = right - Pixels(6);
	m_FieldTop = m_At.y + std::floor((height - FieldHeight()) / 2);
}

ListRow::~ListRow()
{
	ImGui::SetCursorScreenPos(m_At);
	ImGui::Dummy({1, Pixels(s_RowHeight)});
}

float ListRow::Left(float width)
{
	ImGui::SetCursorScreenPos({m_Left, m_FieldTop});
	m_Left += Pixels(width + s_Gap);
	return Pixels(width);
}

float ListRow::Right(float width)
{
	m_Right -= Pixels(width);
	ImGui::SetCursorScreenPos({m_Right, m_FieldTop});
	m_Right -= Pixels(s_Gap);
	return Pixels(width);
}

float ListRow::Rest()
{
	ImGui::SetCursorScreenPos({m_Left, m_FieldTop});
	return std::max(m_Right - m_Left, 0.0f);
}

void ListRow::Words(std::string_view text, ImU32 color, float width)
{
	const float wide = width > 0 ? Left(width) : Rest();
	const ImVec2 at = ImGui::GetCursorScreenPos(), end{at.x + wide, at.y + FieldHeight()};
	if (TextIn(ImGui::GetWindowDrawList(), {at.x + Pixels(4), at.y}, end, text, color) &&
		ImGui::IsMouseHoveringRect(at, end) && ImGui::IsWindowHovered())
		ImGui::SetTooltip("%.*s", static_cast<int>(text.size()), text.data()); // All of it.
}

bool FoldButton(const char* id, bool isOpen, float width)
{
	return Button(id, isOpen ? Icon::Down : Icon::Right, {.Width = width, .IconSize = 11, .IconColor = s_Colors.Dim});
}

void WrappedText(const char* text, ImU32 color, float indent)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const float left = window->InnerRect.Min.x + Pixels(10 + indent),
				width = std::max(window->InnerRect.Max.x - Pixels(10) - left, Pixels(40));
	const ImVec2 at = ImGui::GetCursorScreenPos(), size = ImGui::CalcTextSize(text, nullptr, false, width);
	window->DrawList->AddText(
		ImGui::GetFont(), ImGui::GetFontSize(), {left, at.y + Pixels(6)}, color, text, nullptr, width);
	ImGui::Dummy({1, size.y + Pixels(12)});
}

} // namespace Engine::Editor::Ui
