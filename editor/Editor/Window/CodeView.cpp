#include "Editor/Window/CodeView.h"

#include "Editor/Window/Widgets.h"

#include <algorithm>
#include <cmath>

namespace Engine::Editor::Ui
{

void CodeView::Set(std::string code)
{
	m_Code = std::move(code);
	m_Lines.clear();
	for (std::string_view rest = m_Code; !rest.empty();)
	{
		const size_t end = rest.find('\n');
		std::string_view line = rest.substr(0, end);
		if (line.ends_with('\r'))
			line.remove_suffix(1);
		m_Lines.push_back(line);
		rest = end == std::string_view::npos ? std::string_view() : rest.substr(end + 1);
	}
}

void CodeView::Draw(const char* id, ImVec2 size, const Look& look)
{
	ImGui::PushStyleColor(ImGuiCol_ChildBg, s_Colors.Well);
	const bool isSeen = ImGui::BeginChild(id, size, 0, ImGuiWindowFlags_HorizontalScrollbar);
	ImGui::PopStyleColor();
	if (!isSeen)
	{
		ImGui::EndChild();
		return;
	}
	size = ImGui::GetWindowSize();
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImVec2 at = ImGui::GetWindowPos();
	PushFace(Face::Plain, s_SmallTextSize);
	const float height = std::ceil(ImGui::GetTextLineHeight() + Pixels(3)), numbers = TextWidth("0000") + Pixels(12);
	float widest = 0;
	ImGui::SetCursorPosY(Pixels(6));
	ImGuiListClipper clipper;
	clipper.Begin(static_cast<int>(m_Lines.size()), height);
	while (clipper.Step())
		for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
		{
			const size_t index = static_cast<size_t>(i);
			const ImVec2 from = ImGui::GetCursorScreenPos();
			const std::string_view line = m_Lines[index];
			if (const ImU32 color = look.ColorOf ? look.ColorOf(index) : 0)
				list->AddRectFilled({at.x, from.y}, {at.x + size.x, from.y + height}, color);
			TextIn(
				list, from, {from.x + numbers - Pixels(8), from.y + height}, std::to_string(i + 1), s_Colors.Faint, 1);
			const size_t begin = line.find_first_not_of("\t ");
			const bool isRemark = begin != std::string_view::npos && line.substr(begin).starts_with(look.Remark);
			list->AddText({from.x + numbers + Pixels(4), from.y + Pixels(1)}, isRemark ? s_Colors.Dim : s_Colors.Text,
				line.data(), line.data() + line.size());
			widest = std::max(widest, TextWidth(line));
			ImGui::Dummy({numbers + widest + Pixels(16), height});
		}
	PopFace();
	ImGui::SetCursorScreenPos({at.x + size.x - Pixels(46), at.y + Pixels(6)});
	if (Button("##copy code", Icon::Copy, {.IsFlat = false, .Width = Pixels(26)}, "Copy the code"))
		ImGui::SetClipboardText(m_Code.c_str());
	list->AddRectFilled(at, {at.x + 1, at.y + size.y}, s_Colors.Line);
	ImGui::EndChild();
}

} // namespace Engine::Editor::Ui
