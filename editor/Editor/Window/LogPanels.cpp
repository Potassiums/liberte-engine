#include "Editor/Window/LogPanels.h"

#include "Editor/Desktop.h"
#include "Editor/Window/ItemBook.h"
#include "Editor/Window/ScriptRows.h"
#include "Editor/Window/Widgets.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Product.h"

#include <imgui_internal.h>

#include <algorithm>
#include <chrono>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

constexpr const char* s_Marks[] = {"Debug", "Message", "Warning", "Error"};

std::string TimeOf(double seconds)
{
	const int whole = static_cast<int>(seconds);
	return std::format("{:02}:{:02}:{:02}", whole / 3600, whole / 60 % 60, whole % 60);
}

} // namespace

// --- the log ---

void LogPanel::Update(Workspace&)
{
	for (LogEntry& line : Log::ReadAfter(m_LastNumber))
	{
		m_LastNumber = line.Number;
		m_Counts[static_cast<size_t>(line.Level)]++;
		m_IsOld = true;
		Entry* last = m_Entries.empty() ? nullptr : &m_Entries.back();
		if (last && last->Line.Message == line.Message && last->Line.Source == line.Source &&
			last->Line.Level == line.Level)
		{
			last->Times++;
			last->Line.Seconds = line.Seconds;
			continue;
		}
		m_Entries.push_back({std::move(line)});
		if (m_Entries.size() > Log::MostEntries)
			m_Entries.pop_front();
	}
}

const LogEntry* LogPanel::Worst() const
{
	for (const LogLevel level : {LogLevel::Error, LogLevel::Warning})
		if (m_Counts[static_cast<size_t>(level)] > 0)
			for (auto entry = m_Entries.rbegin(); entry != m_Entries.rend(); ++entry)
				if (entry->Line.Level == level)
					return &entry->Line;
	return nullptr;
}

void LogPanel::Clear()
{
	m_Entries.clear();
	m_Counts = {};
	m_IsOld = m_IsAtEnd = true;
}

void LogPanel::Arrange()
{
	m_IsOld = false;
	m_Lines.clear();
	m_Longest = 0;
	const bool isShown[] = {m_HasMessages, m_HasMessages, m_HasWarnings, m_HasErrors};
	for (size_t i = 0; i < m_Entries.size(); i++)
	{
		const LogEntry& line = m_Entries[i].Line;
		if (!isShown[static_cast<size_t>(line.Level)] || !HasWords(line.Source + " " + line.Message, m_Search))
			continue;
		m_Lines.push_back(i);
		m_Longest = std::max(m_Longest, line.Message.size());
	}
}

void LogPanel::Download(Workspace& workspace) const
{
	std::string text;
	for (const Entry& entry : m_Entries)
		text += std::format("{}  {:7}  {:10}  {}{}\r\n", TimeOf(entry.Line.Seconds),
			s_Marks[static_cast<size_t>(entry.Line.Level)], entry.Line.Source, entry.Line.Message,
			entry.Times > 1 ? std::format("  x {}", entry.Times) : "");
	const std::filesystem::path folder = DownloadsFolder();
	const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
	const std::string name = std::format("{} {:%Y-%m-%d %H-%M-%S}.log", ProductFileName, now);
	if (const Result<void> good = WriteTextFile(folder / PathFromUtf8(name), text); !good)
		workspace.Say(good.GetError().Describe(), LogLevel::Error);
	else
		workspace.Say(std::format("The log is in your Downloads folder: {}", name));
}

void LogPanel::DrawBar(Workspace& workspace)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	struct Kind
	{
		const char* Name;
		Icon Look;
		ImU32 Color;
		size_t Count;
		bool& IsOn;
		const char* Note;
	};
	const Kind kinds[] = {
		{"Messages", Icon::Info, s_Colors.AccentHot, m_Counts[0] + m_Counts[1], m_HasMessages, "Show or hide messages"},
		{"Warnings", Icon::Warning, s_Colors.Warning, m_Counts[2], m_HasWarnings, "Show or hide warnings"},
		{"Errors", Icon::Error, s_Colors.Bad, m_Counts[3], m_HasErrors, "Show or hide errors"},
	};
	const auto number = [](size_t count) { return count > 9999 ? std::string("9999+") : std::to_string(count); };
	const float left = window->InnerRect.Min.x + Pixels(8), right = window->InnerRect.Max.x - Pixels(8),
				top = ImGui::GetCursorScreenPos().y + Pixels(6),
				icons = 3 * Pixels(27) + 2 * Pixels(2) + 2 * Pixels(7) + 2;
	// The search, then the filters: with their names where there is room for both.
	float bare = 0, words = 0;
	for (const Kind& kind : kinds)
	{
		bare += std::max(Pixels(20), std::ceil(TextWidth(number(kind.Count))) + Pixels(10)) + Pixels(35);
		words += TextWidth(kind.Name) + Pixels(12);
	}
	const bool hasNames = right - left >= bare + words + icons + Pixels(170);
	ImGui::SetCursorScreenPos({left, top});
	m_IsOld |= SearchField("search log", "Search the log...", m_Search,
		std::clamp(right - left - bare - (hasNames ? words : 0) - icons - Pixels(12), Pixels(60), Pixels(300)));
	ImGui::SameLine(0, Pixels(8));
	for (const Kind& kind : kinds)
	{
		const std::string count = number(kind.Count);
		if (Button(std::format("{}###{}", hasNames ? kind.Name : "", kind.Name).c_str(), kind.Look,
				{.IsOn = kind.IsOn,
					.IsQuiet = true,
					.IconColor = kind.Color,
					.Count = count.c_str(),
					.CountColor = &kind == kinds ? 0 : kind.Color},
				kind.Note))
		{
			kind.IsOn = !kind.IsOn;
			m_IsOld = true;
		}
		ImGui::SameLine(0, Pixels(5));
	}
	ImGui::SameLine(0, 0);
	ToolGap();
	if (Button("##clear log", Icon::Ban, {.Width = Pixels(27)}, "Empty the log"))
		Clear();
	ImGui::SameLine(0, Pixels(2));
	if (Button("##copy log", Icon::Copy, {.IsEnabled = !m_Lines.empty(), .Width = Pixels(27)},
			"Copy the lines that are shown"))
	{
		std::string all;
		for (const size_t line : m_Lines)
			if (line < m_Entries.size())
				all += std::format("{}: {}\n", m_Entries[line].Line.Source, m_Entries[line].Line.Message);
		ImGui::SetClipboardText(all.c_str());
		workspace.Say("Copied");
	}
	ImGui::SameLine(0, Pixels(2));
	if (Button("##download log", Icon::Download, {.Width = Pixels(27)},
			"Save the whole log as a text file in your Downloads folder"))
		Download(workspace);
	ImGui::SetCursorScreenPos({window->InnerRect.Min.x, top + FieldHeight() + Pixels(6)});
}

void LogPanel::Draw(Workspace& workspace)
{
	DrawBar(workspace);
	if (m_IsOld)
		Arrange();
	const float height = Pixels(26), glyph = Pixels(16);
	float tag = Pixels(40);
	PushFace(Face::Plain, s_SmallTextSize);
	for (const size_t line : m_Lines)
		if (line + 200 > m_Entries.size()) // The last ones say how wide it has to be.
			tag = std::max(tag, TextWidth(m_Entries[line].Line.Source));
	PopFace();
	tag = std::min(tag, Pixels(110)) + Pixels(12);
	const float timeAt = Pixels(8) + glyph + Pixels(8), tagAt = timeAt + TextWidth("00:00:00") + Pixels(10),
				textAt = tagAt + tag + Pixels(10), widest = textAt + float(m_Longest) * TextWidth("0") + Pixels(60);
	ImGui::PushStyleColor(ImGuiCol_ChildBg, s_Colors.Well);
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	ImGui::BeginChild("lines", {0, 0}, 0, ImGuiWindowFlags_HorizontalScrollbar | ImGuiWindowFlags_NoNavInputs);
	const ImGuiWindow* body = ImGui::GetCurrentWindow();
	ImDrawList* list = body->DrawList;
	constexpr Icon icons[] = {Icon::Bug, Icon::Info, Icon::Warning, Icon::Error};
	const ImU32 inks[] = {s_Colors.Dim, s_Colors.Text, s_Colors.Warning, s_Colors.Bad};
	const float left = body->InnerRect.Min.x, right = body->InnerRect.Max.x;
	bool wantsMenu = false;
	ImGuiListClipper clipper;
	clipper.Begin(static_cast<int>(m_Lines.size()), height);
	while (clipper.Step())
		for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
		{
			const Entry& entry = m_Entries[m_Lines[static_cast<size_t>(i)]];
			const LogEntry& line = entry.Line;
			const size_t level = static_cast<size_t>(line.Level);
			const ImVec2 at = ImGui::GetCursorScreenPos();
			const float bottom = at.y + height;
			if (ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect({left, at.y}, {right, bottom}))
			{
				list->AddRectFilled({left, at.y}, {right, bottom}, s_Colors.Hover);
				if (ImGui::IsMouseReleased(1))
				{
					m_Picked = line.Message;
					wantsMenu = true;
				}
				if (ImGui::IsMouseDoubleClicked(0))
					if (const auto places = FindScriptPlaces(workspace.Edited.Assets(), line.Message); !places.empty())
						workspace.OpenScript(places.front().Script, places.front().Line);
			}
			list->AddRectFilled({left, bottom - 1}, {right, bottom}, Mixed(s_Colors.Well, s_Colors.Edge, 0.32f));
			DrawIcon(list, icons[level], {at.x + Pixels(8), at.y + std::floor((height - glyph) / 2)}, glyph,
				line.Level == LogLevel::Info ? s_Colors.Dim : inks[level]);
			TextIn(list, {at.x + timeAt, at.y}, {at.x + tagAt, bottom - 1}, TimeOf(line.Seconds),
				Mixed(s_Colors.Well, s_Colors.Dim, 0.82f));
			const ImVec2 box(at.x + tagAt, at.y + Pixels(4)), end(box.x + tag, bottom - Pixels(4));
			list->AddRectFilled(box, end, s_Colors.Strip, Pixels(3));
			list->AddRect(box, end, Fade(s_Colors.Edge, 0.7f), Pixels(3), 1.0f);
			PushFace(Face::Plain, s_SmallTextSize);
			TextIn(
				list, {box.x + Pixels(4), at.y - 1}, {end.x - Pixels(4), bottom - 1}, line.Source, s_Colors.Text, 0.5f);
			PopFace();
			const float y = at.y + std::floor((height - ImGui::GetTextLineHeight()) / 2);
			// A message of several lines goes on in its first one.
			std::string text = line.Message;
			std::ranges::replace(text, '\n', ' ');
			list->AddText({at.x + textAt, y}, inks[level], text.c_str());
			if (entry.Times > 1)
				list->AddText({at.x + textAt + TextWidth(text) + Pixels(16), y}, s_Colors.Dim,
					std::format("x {}", entry.Times).c_str());
			ImGui::Dummy({widest, height});
		}
	clipper.End();
	if (wantsMenu)
		ImGui::OpenPopup("log line");
	if (BeginContextMenu("log line"))
	{
		if (MenuItem("Copy Line", Icon::Copy))
			ImGui::SetClipboardText(m_Picked.c_str());
		// Where it happened, and who had called that.
		const std::vector<ScriptPlaceInText> places = FindScriptPlaces(workspace.Edited.Assets(), m_Picked);
		for (size_t i = 0; i < places.size(); i++)
			if (workspace.CanOpenScript(places[i].Script) &&
				MenuItem(std::format("Open {}, line {}###place {}", places[i].Path, places[i].Line, i).c_str(),
					Icon::Script))
				workspace.OpenScript(places[i].Script, places[i].Line);
		EndPopupMenu();
	}
	if (m_Lines.empty())
		EmptyNote(Icon::Log, m_Entries.empty() ? "Nothing was said yet" : "No line fits");

	// It stays at the newest line until one scrolls up, and again once one is back down.
	const bool isDown = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1;
	if (ImGui::IsWindowHovered() && (ImGui::GetIO().MouseWheel != 0 || ImGui::IsMouseDown(0)))
		m_IsAtEnd = isDown && ImGui::GetIO().MouseWheel <= 0;
	if (!m_IsAtEnd && !isDown)
	{
		const float wide = Pixels(27);
		ImGui::SetCursorScreenPos({right - wide - Pixels(10), body->InnerRect.Max.y - FieldHeight() - Pixels(8)});
		if (Button("##newest", Icon::Down, {.IsFlat = false, .Width = wide, .IconSize = 14}, "Down to the newest line"))
			m_IsAtEnd = true;
	}
	if (m_IsAtEnd && !isDown)
	{
		ImGui::SetScrollY(ImGui::GetScrollMaxY());
		workspace.StayAwake();
	}
	ImGui::EndChild();
	ImGui::PopStyleVar();
	ImGui::PopStyleColor();
}

// --- the history ---

void HistoryPanel::Draw(Workspace& workspace)
{
	const History& history = workspace.Edited.GetHistory();
	const std::vector<History::Step>& steps = history.Steps();
	const size_t now = history.Position();
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	ImDrawList* list = window->DrawList;
	const float height = RowHeight(), left = window->InnerRect.Min.x, right = window->InnerRect.Max.x,
				glyph = Pixels(13);
	size_t to = now;
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	ImGui::BeginDisabled(!workspace.IsEditing());
	ImGuiListClipper clipper;
	clipper.Begin(static_cast<int>(steps.size()) + 1, height);
	while (clipper.Step())
		for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
		{
			const size_t step = static_cast<size_t>(i);
			const ImVec2 at(left, ImGui::GetCursorScreenPos().y), end(right, at.y + height);
			ImGui::SetCursorScreenPos(at);
			ImGui::PushID(i);
			if (ImGui::InvisibleButton("step", {right - left, height}))
				to = step;
			const char* name = step == 0 ? "As it was opened" : steps[step - 1].Label.c_str();
			NameItem(ImGui::GetItemID(), name);
			const bool isNow = step == now, isUndone = step > now;
			if (isNow)
				DrawSelectedRow(list, at, end, ImGui::IsWindowFocused());
			else if (ImGui::IsItemHovered())
				list->AddRectFilled(at, end, s_Colors.Hover);
			DrawIcon(list,
				step == 0  ? Icon::World
				: isUndone ? Icon::Redo
						   : Icon::Check,
				{at.x + Pixels(8), at.y + std::floor((height - glyph) / 2)}, glyph,
				isUndone ? s_Colors.Faint
				: isNow  ? s_Colors.Bright
						 : s_Colors.Dim);
			const float after = at.x + Pixels(28), wide = TextWidth(name) + Pixels(10);
			TextIn(list, {after, at.y}, {right - Pixels(8), end.y}, name,
				isUndone ? s_Colors.Dim
				: isNow  ? s_Colors.Bright
						 : s_Colors.Text);
			if (step > 0 && after + wide < right - Pixels(8))
				TextIn(list, {after + wide, at.y}, {right - Pixels(8), end.y}, steps[step - 1].About,
					isUndone ? s_Colors.Faint
					: isNow  ? s_Colors.Text
							 : s_Colors.Dim);
			ImGui::PopID();
		}
	clipper.End();
	ImGui::EndDisabled();
	if (m_Seen != steps.size()) // The newest one comes into sight.
	{
		m_Seen = steps.size();
		ImGui::SetScrollY(std::max(0.0f, float(now + 2) * height - window->InnerRect.GetHeight()));
	}
	ImGui::PopStyleVar();
	for (; to < now && to < history.Position();)
		if (!workspace.Run("Edit.Undo"))
			break;
	for (; to > now && to > history.Position();)
		if (!workspace.Run("Edit.Redo"))
			break;
}

} // namespace Engine::Editor::Ui
