// The upper part of the Timeline: the ruler with the playhead, the part of the clip that is played, and a row of keys
// for each part of the chosen joints that has any.
#include "Editor/Window/Animation/TimelinePanel.h"
#include "Editor/Window/CanvasLook.h"
#include "Editor/Window/ItemBook.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float RowPoints = 22;

float NiceFrames(float least) // The next of 1, 2, 5, 10, 20, 50 ... frames.
{
	float step = 1;
	for (int i = 0; i < 12 && step < least; i++)
		step *= i % 3 == 1 ? 2.5f : 2.0f;
	return step;
}

float RoomBeside(float frames) // So that the first key and the last can be taken hold of.
{
	return std::max(frames * 0.035f, 0.4f);
}

} // namespace

void TimelinePanel::ShowRange()
{
	const float room = RoomBeside(m_End - m_Start);
	m_From = m_Start - room;
	m_To = m_End + room;
}

void TimelinePanel::DrawKeys(ImVec2 at, ImVec2 size)
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	float& points = m_Workspace.Settings().Timeline.Keys;
	const float least = Pixels(60), most = std::max(least, size.y - Pixels(90)), divider = Pixels(5),
				high = std::floor(std::clamp(Pixels(points), least, most)),
				names = std::floor(std::clamp(size.x * 0.27f, Pixels(150), Pixels(224))), ruler = Pixels(22),
				bar = Pixels(17);
	m_Left = at.x + names;
	m_Right = std::max(m_Left + 10, at.x + size.x);
	list->AddRectFilled(at, {at.x + size.x, at.y + high}, s_CanvasGround);
	list->AddRectFilled(at, {m_Left, at.y + high}, s_Colors.Side);

	// Where it is and how long, beside the frames.
	TextIn(list, {at.x + Pixels(10), at.y}, {m_Left, at.y + ruler}, std::format("{:.2f} s", SecondsOf(m_Frame)),
		s_Colors.Text);
	const std::string rate = std::format("{} at {} fps", FrameText(Length()), FrameText(Rate()));
	const float width = TextWidth(rate) + Pixels(8), left = m_Left - Pixels(6) - width;
	ImGui::SetCursorScreenPos({left, at.y});
	const bool canChange = m_Desk.CanChange();
	if (ImGui::InvisibleButton("clip length", {width, ruler}) && CanEdit())
		Open(Menu::Length, {left, at.y + ruler + Pixels(2)});
	const bool isHot = ImGui::IsItemHovered() && canChange;
	Hint(canChange ? "How many frames it has, and how many go by in a second.\nClick: change them"
				   : "How many frames it has, and how many go by in a second");
	TextIn(list, {left, at.y}, {left + width, at.y + ruler}, rate, isHot ? s_Colors.Bright : s_Colors.Dim, 0.5f);

	const bool isWhole = m_Start == 0 && m_End == Length();
	TextIn(list, {at.x + Pixels(10), at.y + ruler}, {m_Left - Pixels(28), at.y + ruler + bar},
		isWhole ? "Whole clip" : "Range", s_Colors.Dim);
	if (!isWhole)
	{
		ImGui::SetCursorScreenPos({m_Left - Pixels(26), at.y + ruler - Pixels(1)});
		if (Button("##whole clip", Icon::Reset,
				{.Width = Pixels(22), .Height = bar + Pixels(2), .IconSize = 12, .IconColor = s_Colors.Dim},
				"Play all of the clip again"))
		{
			m_Start = 0;
			m_End = Length();
			ShowRange();
		}
	}
	DrawRuler({m_Left, at.y}, {m_Right - m_Left, ruler});
	DrawRange({m_Left, at.y + ruler}, {m_Right - m_Left, bar});
	DrawRows({at.x, at.y + ruler + bar}, {size.x, high - ruler - bar});
	list->AddRectFilled({m_Left - 1, at.y}, {m_Left, at.y + high}, s_Colors.Line);

	if (const float x = std::floor(ToX(m_Frame)) + 0.5f; x >= m_Left && x <= m_Right) // The playhead, with its number.
	{
		const std::string text = m_IsPlaying ? std::format("{:.0f}", std::floor(m_Frame + 0.001f)) : FrameText(m_Frame);
		list->AddLine({x, at.y + ruler}, {x, at.y + high}, ColorOfHead(), Pixels(1.4f));
		const float wide = std::max(Pixels(24), TextWidth(text) + Pixels(10)),
					low = std::floor(std::clamp(x - wide / 2, m_Left, std::max(m_Left, m_Right - wide)));
		const ImVec2 from(low, at.y + Pixels(2)), to(low + wide, at.y + ruler - Pixels(1));
		list->AddRectFilled(from, to, m_Loose.empty() ? s_Colors.Accent : s_LooseColor, Pixels(3));
		TextIn(list, from, to, text, m_Loose.empty() ? s_Colors.Bright : s_Colors.Well, 0.5f);
	}

	if (size.y - high - divider > Pixels(40))
		DrawCurves({at.x, at.y + high + divider}, {size.x, size.y - high - divider});
	ImGui::SetCursorScreenPos({at.x, at.y + high});
	ImGui::InvisibleButton("##keys and curves", {size.x, divider});
	const bool isDivider = ImGui::IsItemHovered() || ImGui::IsItemActive();
	if (isDivider)
		ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
	if (ImGui::IsItemActive())
		points = std::clamp(ImGui::GetIO().MousePos.y - at.y - divider / 2, least, most) / ThemeScale();
	list->AddRectFilled(
		{at.x, at.y + high}, {at.x + size.x, at.y + high + divider}, isDivider ? s_Colors.Accent : s_Colors.Line);

	// A click on the rows counts only now, when a number that was being typed has gone to the keys it is for.
	const RowsClick click = std::exchange(m_RowsClick, RowsClick::None);
	if (click == RowsClick::Left)
		PressKeys(true);
	else if (click == RowsClick::Right)
	{
		const std::vector<KeyRef> hit = KeysUnderRows();
		if (!std::ranges::all_of(hit, [&](const KeyRef& key) { return m_Chosen.Has(key); }))
		{
			m_Chosen.Clear();
			for (const KeyRef& key : hit)
				m_Chosen.Add(key);
		}
		m_IsMenuInRows = true;
		Open(Menu::Keys, ImGui::GetIO().MousePos);
	}
	UseMouse();
}

void TimelinePanel::DrawRuler(ImVec2 at, ImVec2 size)
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImVec2 end(at.x + size.x, at.y + size.y);
	list->AddRectFilled(at, end, m_HasAutoKeys ? Mixed(s_Colors.Header, s_AutoKeyRed, 0.16f) : s_Colors.Header);
	ImGui::SetCursorScreenPos(at);
	ImGui::InvisibleButton("ruler", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle);
	NameItem(ImGui::GetItemID(), "ruler");
	if (ImGui::IsItemActivated() && ImGui::IsMouseClicked(ImGuiMouseButton_Middle) && m_Act == Act::None)
	{
		Begin(Act::Pan, true);
		m_IsInRows = true;
	}
	if (ImGui::IsItemActive() && m_Act != Act::Pan)
		StopAt(std::round(ToFrame(ImGui::GetIO().MousePos.x)));
	if (ImGui::IsItemHovered())
		TurnWheel(false);
	list->PushClipRect(at, end, true);
	const float each = size.x / (m_To - m_From), step = NiceFrames(Pixels(46) / each),
				fine = NiceFrames(Pixels(7) / each);
	PushFace(Face::Plain, 14);
	for (float frame = std::ceil(m_From / fine) * fine; frame <= m_To; frame += fine)
	{
		const float x = std::floor(ToX(frame)) + 0.5f;
		const bool hasNumber = std::abs(frame / step - std::round(frame / step)) < 0.01f,
				   isPlayed = frame >= m_Start - 0.01f && frame <= m_End + 0.01f;
		list->AddLine(
			{x, end.y - Pixels(hasNumber ? 7.0f : 4.0f)}, {x, end.y}, hasNumber ? s_Colors.Dim : s_Colors.Faint);
		if (hasNumber)
			TextIn(list, {x + Pixels(4), at.y}, {x + Pixels(60), end.y - Pixels(2)}, FrameText(frame),
				isPlayed ? s_Colors.Dim : s_Colors.Faint);
	}
	PopFace();
	list->PopClipRect();
}

// All of the clip across the whole width, and in it the part that is played: its ends and its middle can be dragged.
void TimelinePanel::DrawRange(ImVec2 at, ImVec2 size)
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const float length = Length(), room = RoomBeside(length), all = length + 2 * room;
	const auto place = [&](float frame) { return at.x + (frame + room) / all * size.x; };
	const float grip = Pixels(9), top = at.y + Pixels(3), bottom = at.y + size.y - Pixels(3);
	list->AddRectFilled(at, {at.x + size.x, at.y + size.y}, s_Colors.Well);
	ImGui::SetCursorScreenPos(at);
	ImGui::InvisibleButton("range", size);
	NameItem(ImGui::GetItemID(), "range");
	const ImGuiIO& io = ImGui::GetIO();
	const float low = std::floor(place(m_Start) - grip / 2),
				high = std::floor(std::max(place(m_End) + grip / 2, low + 3 * grip));
	const auto under = [&](float x)
	{
		return x >= low && x < low + grip     ? RangePart::Start
			   : x > high - grip && x <= high ? RangePart::End
			   : x > low && x < high          ? RangePart::Whole
											  : RangePart::None;
	};
	if (ImGui::IsItemActivated())
	{
		m_RangePart = under(io.MousePos.x);
		m_Pressed = io.MousePos;
		m_LastMouse = {m_Start, m_End};
	}
	if (ImGui::IsItemActive() && m_RangePart != RangePart::None)
	{
		const float by = std::round((io.MousePos.x - m_Pressed.x) / size.x * all);
		if (m_RangePart == RangePart::Start)
			m_Start = std::clamp(m_LastMouse.x + by, 0.0f, std::max(0.0f, m_End - 1));
		else if (m_RangePart == RangePart::End)
			m_End = std::clamp(m_LastMouse.y + by, std::min(m_Start + 1, length), length);
		else
		{
			const float go = std::clamp(by, -m_LastMouse.x, length - m_LastMouse.y);
			m_Start = m_LastMouse.x + go;
			m_End = m_LastMouse.y + go;
		}
		ShowRange();
	}
	if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
	{
		m_Start = 0;
		m_End = length;
		m_RangePart = RangePart::None;
		ShowRange();
	}
	const RangePart hot = ImGui::IsItemActive()    ? m_RangePart
						  : ImGui::IsItemHovered() ? under(io.MousePos.x)
												   : RangePart::None;
	if (hot != RangePart::None)
		ImGui::SetMouseCursor(hot == RangePart::Whole ? ImGuiMouseCursor_ResizeAll : ImGuiMouseCursor_ResizeEW);
	list->AddRectFilled(
		{low, top}, {high, bottom}, hot == RangePart::Whole ? s_Colors.ButtonHot : s_Colors.Button, Pixels(3));
	for (const RangePart part : {RangePart::Start, RangePart::End})
	{
		const float x = part == RangePart::Start ? low : high - grip, middle = std::floor(x + grip / 2) + 0.5f;
		list->AddRectFilled(
			{x, top}, {x + grip, bottom}, hot == part ? s_Colors.AccentHot : s_Colors.EdgeHot, Pixels(3));
		list->AddLine({middle, top + Pixels(3)}, {middle, bottom - Pixels(3)}, s_Colors.Well);
	}
	if (!ImGui::IsItemActive())
		Hint("What is played: drag its ends, or all of it.\nDouble-click: the whole clip");
	if (const float x = std::floor(place(m_Frame)) + 0.5f; x > at.x && x < at.x + size.x)
		list->AddLine({x, at.y + 1}, {x, at.y + size.y - 1}, Fade(ColorOfHead(), 0.8f), Pixels(1.4f));
}

void TimelinePanel::DrawRows(ImVec2 at, ImVec2 size)
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const float high = Pixels(RowPoints);
	m_RowsLow = {m_Left, at.y};
	m_RowsHigh = {at.x + size.x, at.y + size.y};
	const float most = std::max(0.0f, float(m_Rows.size()) * high - size.y);
	m_RowsTop = std::clamp(m_RowsTop, 0.0f, most);
	ImGui::SetCursorScreenPos(m_RowsLow);
	ImGui::SetNextItemAllowOverlap();
	ImGui::InvisibleButton("keys", {std::max(1.0f, m_RowsHigh.x - m_RowsLow.x), std::max(1.0f, size.y)},
		ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
	NameItem(ImGui::GetItemID(), "keys");
	if (ImGui::IsItemHovered())
		TurnWheel(false);
	if (ImGui::IsItemActivated() && m_Act == Act::None)
	{
		if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
			m_RowsClick = RowsClick::Left;
		else if (ImGui::IsMouseClicked(ImGuiMouseButton_Right))
			m_RowsClick = RowsClick::Right;
		else if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle))
		{
			Begin(Act::Pan, true);
			m_IsInRows = true;
		}
	}
	if (ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(at, {m_Left, m_RowsHigh.y})) // Over their names.
		m_RowsTop -= ImGui::GetIO().MouseWheel * high;
	m_RowsTop = std::clamp(m_RowsTop, 0.0f, most);
	list->PushClipRect(at, m_RowsHigh, true);
	for (const auto& [from, to] : {std::pair{m_Left, ToX(m_Start)}, std::pair{ToX(m_End), m_RowsHigh.x}})
		if (to > from) // What is not played is darker.
			list->AddRectFilled(
				{std::max(from, m_Left), at.y}, {std::min(to, m_RowsHigh.x), m_RowsHigh.y}, IM_COL32(0, 0, 0, 84));
	const float each = (m_Right - m_Left) / (m_To - m_From);
	for (size_t i = 0; i < m_Rows.size(); i++)
	{
		const Row& row = m_Rows[i];
		const float y = std::floor(at.y + float(i) * high - m_RowsTop), middle = y + high / 2;
		if (y > m_RowsHigh.y || y + high < at.y)
			continue;
		const bool isWhole = !row.Part;
		if (isWhole)
			list->AddRectFilled({m_Left, y}, {m_RowsHigh.x, y + high}, IM_COL32(255, 255, 255, 9));
		list->AddRectFilled({at.x, y + high - 1}, {m_RowsHigh.x, y + high}, s_Colors.Line);
		TextIn(list, {at.x + Pixels(isWhole ? 10.0f : 24.0f), y}, {m_Left - Pixels(6), y + high},
			isWhole ? NameOf(row.Joint) : Editor::NameOf(*row.Part), isWhole ? s_Colors.Text : s_Colors.Dim);
		if (row.Part && IsLocked(row.Joint, *row.Part))
			DrawIcon(list, Icon::Lock, {m_Left - Pixels(22), y + std::floor((high - Pixels(13)) / 2)}, Pixels(13),
				s_Colors.Dim);
		std::map<float, bool> marks; // Those on one frame are one. Whether one of them is chosen.
		for (const ChannelRef& channel : m_Shown)
			if (channel.Joint == row.Joint && (isWhole || PartOf(channel.Channel) == *row.Part))
				for (const CurveKey& key : m_Desk.Doc().CurveOf(channel))
					if (const float frame = FrameOf(key.Seconds); frame >= m_From - 1 && frame <= m_To + 1)
						marks[frame] |= m_Chosen.Has({channel.Joint, channel.Channel, key.Seconds});
		list->PushClipRect(m_RowsLow, m_RowsHigh, true);
		float before = -1e9f;
		for (const bool isOnTop : {false, true})
			for (const auto& [frame, isChosen] : marks)
			{
				if (isChosen != isOnTop)
					continue;
				const float x = ToX(frame), radius = std::clamp(each * 0.55f, Pixels(2), Pixels(isWhole ? 5.0f : 4.5f));
				if (radius <= Pixels(2)) // Closer than they are wide: upright strokes.
				{
					if (!isChosen && x - before < 1.5f)
						continue;
					list->AddRectFilled({std::floor(x), middle - Pixels(5)},
						{std::floor(x) + std::max(1.0f, Pixels(1)), middle + Pixels(5)},
						isChosen ? s_Colors.AccentHot : s_Colors.Faint);
				}
				else
					DrawKeyMark(list, {x, middle}, radius, KeyMark::Key,
						isChosen  ? s_Colors.AccentHot
						: isWhole ? s_Colors.Knob
								  : s_Colors.Dim);
				before = x;
				NamePlace({x, middle},
					std::format("mark {} {}", isWhole ? NameOf(row.Joint) : Editor::NameOf(*row.Part), FrameText(frame))
						.c_str());
			}
		list->PopClipRect();
	}
	if (m_Act == Act::Box && m_IsInRows)
		DrawBox(list, m_Pressed, ImGui::GetIO().MousePos);
	for (const auto& [from, to] : m_InLine)
		if (std::abs(from.x - to.x) < SameKeySeconds) // Over or under each other.
		{
			const float x = std::floor(ToX(FrameOf(to.x))) + 0.5f;
			list->AddLine({x, at.y}, {x, m_RowsHigh.y}, s_LineColor, Pixels(1.4f));
			break;
		}
	list->PopClipRect();
	if (m_Rows.empty())
		TextIn(list, {m_Left + Pixels(12), at.y}, {m_RowsHigh.x, std::min(m_RowsHigh.y, at.y + Pixels(28))},
			m_Joints.empty() ? "Choose a joint below to see its keys"
							 : "This joint has no keys in this clip: it stands still",
			s_Colors.Dim);
	if (most > 0) // There is more than fits.
	{
		const float all = float(m_Rows.size()) * high, bar = std::max(Pixels(16), size.y * size.y / all),
					top = at.y + (size.y - bar) * m_RowsTop / most;
		list->AddRectFilled(
			{m_RowsHigh.x - Pixels(5), top}, {m_RowsHigh.x - Pixels(2), top + bar}, s_Colors.EdgeHot, Pixels(2));
	}
}

std::vector<KeyRef> TimelinePanel::KeysUnderRows() const
{
	std::vector<KeyRef> hit;
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	const int at = static_cast<int>(std::floor((mouse.y - m_RowsLow.y + m_RowsTop) / Pixels(RowPoints)));
	if (at < 0 || static_cast<size_t>(at) >= m_Rows.size())
		return hit;
	const Row& row = m_Rows[static_cast<size_t>(at)];
	const float reach = Pixels(6) / (m_Right - m_Left) * (m_To - m_From), frame = ToFrame(mouse.x);
	const auto each = [&](const auto& use)
	{
		for (const ChannelRef& channel : m_Shown)
			if (channel.Joint == row.Joint && (!row.Part || PartOf(channel.Channel) == *row.Part) &&
				!m_LockedChannels.contains(channel))
				for (const CurveKey& key : m_Desk.Doc().CurveOf(channel))
					use(channel, key.Seconds);
	};
	float best = reach, seconds = -1; // The nearest time with a key, and then all that is there.
	each(
		[&](const ChannelRef&, float at_)
		{
			if (const float off = std::abs(FrameOf(at_) - frame); off < best)
			{
				best = off;
				seconds = at_;
			}
		});
	if (seconds >= 0)
		each(
			[&](const ChannelRef& channel, float at_)
			{
				if (std::abs(at_ - seconds) < SameKeySeconds)
					hit.push_back({channel.Joint, channel.Channel, at_});
			});
	return hit;
}

} // namespace Engine::Editor::Ui
