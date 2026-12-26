// The lower part of the Timeline: what the chosen keys are, every joint with the nine curves of those that are chosen,
// and the curves themselves with their keys and handles.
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

float NiceStep(float least)
{
	const float ten = std::pow(10.0f, std::floor(std::log10(std::max(least, 1e-9f))));
	for (const float by : {1.0f, 2.0f, 5.0f})
		if (ten * by >= least)
			return ten * by;
	return ten * 10;
}

std::string ShortText(float value, int places)
{
	const float unit = std::pow(10.0f, float(places));
	return std::format("{:.{}f}", std::round(value * unit) / unit + 0.0f, places); // Never "-0.0".
}

} // namespace

// --- what is seen, and what is chosen ---

void TimelinePanel::Gather()
{
	const ClipDoc& doc = m_Desk.Doc();
	m_Shown.clear();
	m_Rows.clear();
	KeySet kept;
	for (const int joint : m_Joints)
	{
		const bool isPicked = std::ranges::any_of(m_Picked, [&](const ChannelRef& one) { return one.Joint == joint; });
		const size_t first = m_Rows.size();
		for (int channel = 0; channel < s_ChannelCount; channel++)
		{
			const ChannelRef ref{joint, channel};
			const Curve& curve = doc.CurveOf(ref);
			if (m_HiddenChannels.contains(ref) || (isPicked ? !m_Picked.contains(ref) : curve.empty()))
				continue;
			m_Shown.push_back(ref);
			if (curve.empty())
				continue;
			if (m_Rows.size() == first)
				m_Rows.push_back({joint, {}});
			if (m_Rows.back().Part != PartOf(channel))
				m_Rows.push_back({joint, PartOf(channel)});
			if (m_Chosen.IsEmpty() || m_LockedChannels.contains(ref))
				continue;
			for (const CurveKey& key : curve)
				if (const KeyRef one{joint, channel, key.Seconds}; m_Chosen.Has(one))
					kept.Add(one);
		}
	}
	m_Chosen = std::move(kept);
}

bool TimelinePanel::IsLocked(int joint, JointPart part) const
{
	const int first = static_cast<int>(part) * 3;
	return m_LockedChannels.contains({joint, first}) || m_LockedChannels.contains({joint, first + 1}) ||
		   m_LockedChannels.contains({joint, first + 2});
}

vec3 TimelinePanel::NumbersOf(int joint, JointPart part) const
{
	const auto loose = m_Loose.find({joint, part});
	return loose != m_Loose.end() ? loose->second : m_Desk.Doc().ValuesOf(joint, part, SecondsOf(KeyFrame()));
}

std::string TimelinePanel::NamesOfJoints() const
{
	return m_Joints.size() == 1 ? NameOf(m_Joints.back()) : CountText(m_Joints.size(), "joint", "joints");
}

std::string TimelinePanel::NameOfChosen() const
{
	const std::span<const KeyRef> keys = m_Chosen.All();
	if (keys.empty())
		return {};
	const KeyRef& first = keys.front();
	const auto areAll = [&](const auto& same) { return std::ranges::all_of(keys, same); };
	if (!areAll([&](const KeyRef& key) { return key.Joint == first.Joint; }))
	{
		std::set<int> joints;
		for (const KeyRef& key : keys)
			joints.insert(key.Joint);
		return CountText(joints.size(), "joint", "joints");
	}
	const std::string name = NameOf(first.Joint);
	if (areAll([&](const KeyRef& key) { return key.Channel == first.Channel; }))
		return std::format("{}, {}", name, NameOfChannel(first.Channel));
	if (areAll([&](const KeyRef& key) { return PartOf(key.Channel) == PartOf(first.Channel); }))
		return std::format("{}, {}", name, Editor::NameOf(PartOf(first.Channel)));
	return name;
}

void TimelinePanel::ChooseJoint(int joint, bool isMore)
{
	const auto at = std::ranges::find(m_Joints, joint);
	if (isMore && at != m_Joints.end() && m_Joints.size() > 1)
		m_Joints.erase(at);
	else
	{
		if (!isMore)
		{
			m_Joints.clear();
			m_Picked.clear();
		}
		else if (at != m_Joints.end())
			m_Joints.erase(at);
		m_Joints.push_back(joint);
	}
	m_JointNames.clear();
	for (const int one : m_Joints)
		m_JointNames.push_back(NameOf(one));
	m_WantsToFit = true;
	m_RowsTop = 0;
}

void TimelinePanel::ChooseAll()
{
	for (const ChannelRef& channel : m_Shown)
		if (!m_LockedChannels.contains(channel))
			for (const CurveKey& key : m_Desk.Doc().CurveOf(channel))
				m_Chosen.Add({channel.Joint, channel.Channel, key.Seconds});
}

// --- which part of the curves is seen ---

void TimelinePanel::FitValues()
{
	const ClipDoc& doc = m_Desk.Doc();
	float low = std::numeric_limits<float>::max(), high = -low;
	const auto see = [&](float value)
	{
		low = std::min(low, value);
		high = std::max(high, value);
	};
	for (const ChannelRef& channel : m_Shown)
	{
		const JointPart part = PartOf(channel.Channel);
		const int axis = channel.Channel % 3;
		see(doc.ValuesOf(channel.Joint, part, SecondsOf(std::max(m_From, m_Start)))[axis]);
		see(doc.ValuesOf(channel.Joint, part, SecondsOf(std::min(m_To, m_End)))[axis]);
		for (const CurveKey& key : doc.CurveOf(channel))
			if (const float frame = FrameOf(key.Seconds); frame >= m_From && frame <= m_To)
				see(key.Value);
	}
	if (low > high)
	{
		low = -1;
		high = 1;
	}
	const float middle = (low + high) / 2,
				half = std::max({(high - low) / 2 * 1.16f, std::abs(middle) * 0.02f, 0.0005f});
	m_Lowest = middle - half;
	m_Highest = middle + half;
}

void TimelinePanel::FrameAll()
{
	ShowRange();
	m_WantsToFit = true;
}

void TimelinePanel::FrameChosen()
{
	if (m_Chosen.IsEmpty())
		return FrameAll();
	const ClipDoc& doc = m_Desk.Doc();
	float from = std::numeric_limits<float>::max(), to = -from, low = from, high = -from;
	for (const KeyRef& key : m_Chosen.All())
	{
		from = std::min(from, FrameOf(key.Seconds));
		to = std::max(to, FrameOf(key.Seconds));
	}
	for (const KeyRef& key : m_Chosen.All()) // With the way to them and from them.
	{
		const float frame = FrameOf(key.Seconds);
		for (const float at : {from - 2, frame - 1, frame, frame + 1, to + 2})
		{
			const float value = doc.ValuesOf(key.Joint, PartOf(key.Channel), SecondsOf(at))[key.Channel % 3];
			low = std::min(low, value);
			high = std::max(high, value);
		}
	}
	const float across = std::max((to - from) / 2 * 1.3f, 3.0f),
				up = std::max({(high - low) / 2 * 1.4f, std::abs(high + low) * 0.02f, 0.0005f});
	m_From = (from + to) / 2 - across;
	m_To = (from + to) / 2 + across;
	m_Lowest = (low + high) / 2 - up;
	m_Highest = (low + high) / 2 + up;
}

// --- how it lies in the window ---

void TimelinePanel::DrawCurves(ImVec2 at, ImVec2 size)
{
	const float bar = Pixels(33), names = m_Left - at.x;
	DrawCurveBar(at, size.x);
	if (size.y - bar < Pixels(20))
		return;
	DrawJoints({at.x, at.y + bar}, {names, size.y - bar});
	DrawCanvas({m_Left, at.y + bar}, {m_Right - m_Left, size.y - bar});
}

void TimelinePanel::DrawCurveBar(ImVec2 at, float width)
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const float high = Pixels(33), names = m_Left - at.x, y = at.y + std::floor((high - FieldHeight()) / 2),
				each = Pixels(27), end = at.x + width;
	list->AddRectFilled(at, {end, at.y + high}, s_Colors.Panel);
	list->AddRectFilled({at.x, at.y + high - 1}, {end, at.y + high}, s_Colors.Line);
	ImGui::SetCursorScreenPos({at.x + Pixels(5), y});
	SearchField("##find joint", "Search joints...", m_JointWords, names - Pixels(8) - each);
	ImGui::SetCursorScreenPos({m_Left - each - Pixels(1), y});
	if (Button("##joints that move", Icon::Filter, {.IsOn = m_HasOnlyMoving, .Width = each - Pixels(1)},
			"Only joints that move in this clip"))
		m_HasOnlyMoving = !m_HasOnlyMoving;

	TimelineSettings& settings = m_Workspace.Settings().Timeline;
	float x = m_Left + Pixels(8);
	const float more = Pixels(15); // The arrow beside the magnet.
	const int buttons = std::clamp(static_cast<int>((end - Pixels(6) - more - x) / each), 0, 4);
	const float right = end - Pixels(6) - more - float(buttons) * each - Pixels(8);

	// What is chosen: its frame, its value, and how it goes on from there.
	const ClipDoc& doc = m_Desk.Doc();
	const std::vector<KeyRef> keys(m_Chosen.All().begin(), m_Chosen.All().end());
	if (!keys.empty())
	{
		const CurveKey first = *doc.KeyOf(keys.front());
		const KeyWay firstWay = doc.WayOf(keys.front());
		bool isOneFrame = true, isOneValue = true, isOneWay = true, isOneKind = true, isOneEase = true, areEased = true,
			 sharesCurve = false;
		std::set<ChannelRef> channels;
		for (const KeyRef& ref : keys)
		{
			const CurveKey& key = *doc.KeyOf(ref);
			isOneFrame &= std::abs(key.Seconds - first.Seconds) < SameKeySeconds;
			isOneValue &= key.Value == first.Value;
			isOneWay &= doc.WayOf(ref) == firstWay;
			isOneKind &= key.In == first.In && key.Out == first.In;
			isOneEase &= key.Ease == first.Ease;
			areEased &= IsEased(key.Way);
			sharesCurve |= !channels.insert(ref.On()).second;
		}
		const bool canChange = m_Desk.CanChange();
		struct Opener
		{
			const char* Text;
			Icon Look;
			const char* Id;
			const char* Hint;
			const char* Keys;
			Menu Opens;
		};
		const auto opener = [](bool isOne, auto kind, const char* id, const char* hint, const char* shortcut, Menu menu)
		{
			return Opener{
				isOne ? Ui::NameOf(kind) : "Several", isOne ? IconOf(kind) : Icon::None, id, hint, shortcut, menu};
		};
		const Opener openers[] = {
			opener(isOneWay, firstWay, "key way", "Interpolation Mode: how it goes on to the next key", "T", Menu::Way),
			areEased ? opener(isOneEase, first.Ease, "key easing", "Easing Type: at which end it is slow", "Ctrl+E",
						   Menu::Ease)
					 : opener(isOneKind, first.In, "key handles", "Handle Type: how the key's handles lie", "V",
						   Menu::Handles)};
		const auto widthOf = [](const Opener& one, bool hasIcon)
		{ return TextWidth(one.Text) + Pixels(hasIcon && one.Look != Icon::None ? 58.0f : 36.0f); };
		// What is left beside them is for the two numbers: with their names, or at least so wide that they can be read.
		const auto roomFor = [&](bool hasIcon)
		{ return right - x - widthOf(openers[0], hasIcon) - widthOf(openers[1], hasIcon) - Pixels(19); };
		const bool hasIcons = roomFor(true) > 2 * Pixels(76);
		const float field = std::floor(std::clamp(roomFor(hasIcons) / 2, Pixels(66), Pixels(120)));
		const bool hasWords = field >= Pixels(100);
		// From how they were when it began, each time: else a key that is dragged past others would take them away.
		const auto change = [&](bool isFrame, float to, const Edit& edit)
		{
			if (!std::exchange(m_IsFieldDragged, true))
			{
				m_Before = doc;
				m_ChosenBefore = m_Chosen;
			}
			ClipDoc now = m_Before;
			m_Chosen = m_ChosenBefore;
			if (!edit.IsTakenBack)
				m_Chosen = now.Move(m_ChosenBefore, [&](const KeyRef&, float& seconds, float& value)
					{ (isFrame ? seconds : value) = isFrame ? SecondsOf(to) : to; });
			if (edit.IsDone)
				Commit(std::move(now), std::format("{} of {}", isFrame ? "Frame" : "Value", NameOfChosen()));
			else
				m_Desk.Show(std::move(now));
			if (edit.IsDone || edit.IsTakenBack)
				m_IsFieldDragged = false;
		};
		const auto number =
			[&](const char* id, const char* word, bool isFrame, const NumberLook& look, const char* hint)
		{
			const float name = hasWords ? TextWidth(word) + Pixels(6) : 0;
			if (hasWords)
				TextIn(list, {x, y}, {x + name, y + FieldHeight()}, word, s_Colors.Dim);
			double value = isFrame ? std::round(double(FrameOf(first.Seconds)) * 100) / 100 : double(first.Value);
			ImGui::SetCursorScreenPos({x + name, y});
			ImGui::BeginDisabled(!canChange || (isFrame && sharesCurve && !isOneFrame));
			const Edit edit = NumberField(id, value, look, field - name);
			ImGui::EndDisabled();
			Hint(hint);
			AnswerClick();
			if (edit)
				change(isFrame, float(value), edit);
			x += field + Pixels(5);
		};
		if (x + 2 * field < right)
		{
			number("##key frame", "Frame", true,
				{.Low = 0, .High = double(Length()), .Step = 0.5, .HasBar = false, .IsMixed = !isOneFrame},
				"The frame of the chosen key");
			number("##key value", "Value", false,
				{.Step = PartOf(keys.front().Channel) == JointPart::Rotation ? 0.5 : 0.002,
					.HasBar = false,
					.IsMixed = !isOneValue},
				"The value of the chosen key");
			x += Pixels(3);
		}
		for (const Opener& one : openers)
		{
			const float wide = widthOf(one, hasIcons);
			if (x + wide > right)
				continue;
			ImGui::SetCursorScreenPos({x, y});
			if (Button(std::format("{}###{}", one.Text, one.Id).c_str(), hasIcons ? one.Look : Icon::None,
					{.IsEnabled = m_Workspace.IsEditing(), .IsFlat = false, .Opens = true, .Width = wide}, one.Hint,
					one.Keys) &&
				CanEdit())
				Open(one.Opens, {x, y + FieldHeight() + Pixels(2)});
			x += wide + Pixels(3);
		}
		if (const std::string text = CountText(keys.size(), "key", "keys"); x + Pixels(6) + TextWidth(text) < right)
			TextIn(list, {x + Pixels(6), at.y}, {right, at.y + high}, text, s_Colors.Dim);
	}
	else if (!m_Shown.empty())
		TextIn(list, {x, at.y}, {right, at.y + high}, "Click a key, or draw a box round several", s_Colors.Faint);

	x = right + Pixels(8);
	const auto button = [&](const char* id, Icon icon, const char* hint, const char* key, bool isOn = false)
	{
		ImGui::SetCursorScreenPos({x, y});
		x += each;
		return Button(id, icon, {.IsOn = isOn, .Width = each - Pixels(1)}, hint, key);
	};
	if (buttons > 0)
	{
		if (button("##keys snap", Icon::Magnet,
				settings.Snap ? "Snapping\nCtrl while dragging: off" : "Snapping\nCtrl while dragging: on", nullptr,
				settings.Snap))
			settings.Snap = !settings.Snap;
		ImGui::SetCursorScreenPos({x - Pixels(1), y});
		if (Button("##keys snap to", Icon::Down, {.Width = more, .IconSize = 11}, "What to snap to"))
			Open(Menu::SnapTo, {x - each, y + FieldHeight() + Pixels(2)});
		x += more;
	}
	if (buttons > 1 && button("##fewer keys", Icon::Minus, "Fewer keys, as near to the curves as you say", nullptr))
		Open(Menu::Thin, {x - each - Pixels(150), y + FieldHeight() + Pixels(2)});
	if (buttons > 2 && button("##show all keys", Icon::Expand, "Show all", "Home"))
		FrameAll();
	if (buttons > 3 && button("##show chosen keys", Icon::Target, "Show the chosen keys", "F"))
		FrameChosen();
}

// --- the joints ---

void TimelinePanel::DrawJoints(ImVec2 at, ImVec2 size)
{
	const ClipDoc& doc = m_Desk.Doc();
	ImGui::SetCursorScreenPos(at);
	ImGui::PushStyleColor(ImGuiCol_ChildBg, s_Colors.Side);
	const bool isSeen = ImGui::BeginChild("joints", size);
	ImGui::PopStyleColor();
	if (isSeen)
	{
		std::vector<std::pair<int, std::optional<int>>> lines; // A joint, or one of its channels.
		std::optional<size_t> chosenAt;
		for (int joint = 0; static_cast<size_t>(joint) < doc.Joints().size(); joint++)
		{
			const bool isChosen = std::ranges::find(m_Joints, joint) != m_Joints.end();
			if (!HasWords(NameOf(joint), m_JointWords) || (m_HasOnlyMoving && !isChosen && !doc.HasKeys(joint)))
				continue;
			if (!m_Joints.empty() && joint == m_Joints.back())
				chosenAt = lines.size();
			lines.push_back({joint, {}});
			for (int channel = 0; isChosen && channel < s_ChannelCount; channel++)
				lines.push_back({joint, channel});
		}
		const float high = Pixels(23);
		if (m_WantsToReveal && chosenAt)
		{
			ImGui::SetScrollY(std::max(0.0f, (float(*chosenAt) - 0.5f) * high));
			m_WantsToReveal = false;
		}
		if (lines.empty())
		{
			ImGui::SetCursorPos({Pixels(10), Pixels(6)});
			ImGui::TextDisabled("No joint is called that");
		}
		ImGuiListClipper clipper;
		clipper.Begin(static_cast<int>(lines.size()), high);
		while (clipper.Step())
			for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
			{
				const auto& [joint, channel] = lines[static_cast<size_t>(i)];
				ImGui::PushID(joint * (s_ChannelCount + 1) + channel.value_or(-1) + 1);
				DrawJointRow(joint, channel, ImGui::GetContentRegionAvail().x, high);
				ImGui::PopID();
			}
	}
	ImGui::EndChild();
	ImGui::GetWindowDrawList()->AddRectFilled({at.x + size.x - 1, at.y}, {at.x + size.x, at.y + size.y}, s_Colors.Line);
}

void TimelinePanel::DrawJointRow(int joint, std::optional<int> channel, float width, float height)
{
	const ClipDoc& doc = m_Desk.Doc();
	const ImGuiIO& io = ImGui::GetIO();
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImVec2 low = ImGui::GetCursorScreenPos(), high(low.x + width, low.y + height);
	const float each = Pixels(19), icons = 2 * each + Pixels(3);
	const bool isMore = io.KeyShift || io.KeyCtrl;
	const bool isChosen = !channel && std::ranges::find(m_Joints, joint) != m_Joints.end(),
			   isPicked = channel && m_Picked.contains({joint, *channel});
	const std::string name = channel ? NameOfChannel(*channel) : NameOf(joint);
	if (ImGui::InvisibleButton("row", {std::max(1.0f, width - icons), height}))
	{
		if (!channel)
			ChooseJoint(joint, isMore);
		else
		{
			const ChannelRef ref{joint, *channel};
			const bool wasAlone = m_Picked.size() == 1;
			if (!isMore)
				m_Picked.clear();
			if (isPicked && (isMore || wasAlone))
				m_Picked.erase(ref);
			else
				m_Picked.insert(ref);
			m_WantsToFit = true;
		}
	}
	NameItem(ImGui::GetItemID(), ((channel ? "channel " : "joint ") + name).c_str());
	const bool isHot = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(low, high);
	if (isChosen)
		DrawSelectedRow(list, low, high, m_Workspace.InUse == PanelId::Timeline, joint == m_Joints.back());
	else if (isPicked)
		list->AddRectFilled(low, high, s_Colors.SelectedDim);
	else if (isHot)
		list->AddRectFilled(low, high, s_Colors.Hover);

	const int first = channel.value_or(0), last = channel.value_or(s_ChannelCount - 1);
	bool isLocked = true, isHidden = true, hasKeys = false;
	for (int one = first; one <= last; one++)
	{
		isLocked &= m_LockedChannels.contains({joint, one});
		isHidden &= m_HiddenChannels.contains({joint, one});
		hasKeys |= !doc.CurveOf({joint, one}).empty();
	}
	if (!channel)
		TextIn(list, {low.x + Pixels(12), low.y}, {high.x - icons, high.y}, name,
			isChosen || isHot ? s_Colors.Bright
			: hasKeys         ? s_Colors.Text
							  : s_Colors.Faint);
	else
	{
		const JointPart part = PartOf(*channel);
		list->AddRectFilled({low.x + Pixels(18), low.y + Pixels(4)}, {low.x + Pixels(21), high.y - Pixels(4)},
			Fade(s_Colors.Axis(*channel % 3), isHidden  ? 0.3f
											  : hasKeys ? 1.0f
														: 0.45f),
			Pixels(1));
		const std::string value = ShortText(NumbersOf(joint, part)[*channel % 3], part == JointPart::Rotation ? 1 : 3);
		const bool isRoomy = width - icons > Pixels(150);
		const float wide = TextWidth(value), end = isRoomy                         ? icons + wide + Pixels(6)
												   : isHot || isLocked || isHidden ? icons
																				   : Pixels(2);
		TextIn(list, {low.x + Pixels(27), low.y}, {high.x - end, high.y}, name,
			isHidden            ? s_Colors.Faint
			: isPicked || isHot ? s_Colors.Bright
			: hasKeys           ? s_Colors.Text
								: s_Colors.Dim);
		if (isRoomy)
			TextIn(list, {high.x - icons - wide - Pixels(4), low.y}, {high.x - icons, high.y}, value,
				IsLoose(joint, part) ? s_LooseColor
				: hasKeys            ? s_Colors.Dim
									 : s_Colors.Faint);
	}
	const auto toggle =
		[&](float left, const char* id, Icon icon, std::set<ChannelRef>& set, bool isAll, const char* hint)
	{
		ImGui::SetCursorScreenPos({left, low.y});
		if (ImGui::InvisibleButton(id, {each, height}))
			for (int one = first; one <= last; one++)
			{
				if (isAll)
					set.erase({joint, one});
				else
					set.insert({joint, one});
			}
		NameItem(ImGui::GetItemID(), std::format("{} {}", id, name).c_str());
		Hint(hint);
		if (isAll || isHot || isChosen)
			DrawIcon(list, icon,
				{left + std::floor((each - Pixels(13)) / 2), low.y + std::floor((height - Pixels(13)) / 2)}, Pixels(13),
				ImGui::IsItemHovered() ? s_Colors.Bright
				: isAll                ? s_Colors.Text
									   : s_Colors.Faint);
	};
	toggle(high.x - icons, "hide", isHidden ? Icon::EyeOff : Icon::Eye, m_HiddenChannels, isHidden,
		isHidden ? "Show it again" : "Hide it");
	toggle(high.x - icons + each, "lock", Icon::Lock, m_LockedChannels, isLocked,
		isLocked ? "Locked: its keys cannot be changed.\nClick: unlock it" : "Lock it, so that nothing changes it");
	ImGui::SetCursorScreenPos({low.x, high.y});
}

// --- the curves ---

std::optional<ImVec2> TimelinePanel::EndOfHandle(const Curve& curve, size_t key, bool isOut) const
{
	const std::optional<SeenHandle> handle = HandleOf(curve, key, isOut);
	if (!handle)
		return {};
	const ImVec2 at(ToX(FrameOf(curve[key].Seconds)), ToY(curve[key].Value)),
		end(ToX(FrameOf(curve[key].Seconds + handle->To.x)), ToY(curve[key].Value + handle->To.y));
	// Where keys lie close together, that of a straight way would be in front of what is to be dragged: the key.
	if (handle->IsStraight && DistanceOf(at, end) < Pixels(14))
		return {};
	return end;
}

void TimelinePanel::FindUnderMouse()
{
	m_Over.reset();
	m_IsOverHandle = false;
	const ClipDoc& doc = m_Desk.Doc();
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	float closest = Pixels(8);
	for (const KeyRef& ref : m_Chosen.All()) // Only chosen keys show their handles.
	{
		const Curve& curve = doc.CurveOf(ref.On());
		const size_t at = static_cast<size_t>(doc.KeyOf(ref) - curve.data());
		for (const bool isOut : {true, false})
			if (const std::optional<ImVec2> end = EndOfHandle(curve, at, isOut);
				end && DistanceOf(mouse, *end) < closest)
			{
				closest = DistanceOf(mouse, *end);
				m_Over = ref;
				m_IsOverHandle = true;
				m_IsOutHandle = isOut;
			}
	}
	const float reach = SecondsOf(ToFrame(mouse.x + closest) - ToFrame(mouse.x)), seconds = SecondsOf(ToFrame(mouse.x));
	for (const ChannelRef& channel : m_Shown)
	{
		if (m_LockedChannels.contains(channel))
			continue;
		const Curve& curve = doc.CurveOf(channel);
		for (auto key = std::ranges::lower_bound(curve, seconds - reach, {}, &CurveKey::Seconds);
			key != curve.end() && key->Seconds <= seconds + reach; ++key)
		{
			const KeyRef ref{channel.Joint, channel.Channel, key->Seconds};
			const float off = DistanceOf(mouse, {ToX(FrameOf(key->Seconds)), ToY(key->Value)});
			if (off >= closest - (m_Chosen.Has(ref) ? 0 : 0.01f))
				continue;
			closest = off;
			m_Over = ref;
			m_IsOverHandle = false;
		}
	}
}

void TimelinePanel::DrawCanvas(ImVec2 at, ImVec2 size)
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	m_CurvesLow = at;
	m_CurvesHigh = {at.x + size.x, at.y + size.y};
	if (m_WantsToFit && m_Act == Act::None)
	{
		Gather();
		FitValues();
		m_WantsToFit = false;
	}
	ImGui::SetCursorScreenPos(at);
	ImGui::SetNextItemAllowOverlap();
	ImGui::InvisibleButton("curves", size,
		ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
	NameItem(ImGui::GetItemID(), "curves");
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	const bool isHovered = ImGui::IsItemHovered(), isActivated = ImGui::IsItemActivated();
	if (isHovered)
		TurnWheel(true);
	list->PushClipRect(at, m_CurvesHigh, true);
	list->AddRectFilled(at, m_CurvesHigh, s_CanvasGround);

	const float each = (m_Right - m_Left) / (m_To - m_From), frames = std::max(1.0f, NiceStep(Pixels(46) / each)),
				values = NiceStep(Pixels(38) / size.y * (m_Highest - m_Lowest));
	const ImU32 thin = IM_COL32(255, 255, 255, 11), strong = IM_COL32(255, 255, 255, 30);
	for (float frame = std::ceil(m_From / frames) * frames; frame <= m_To; frame += frames)
	{
		const float x = std::floor(ToX(frame)) + 0.5f;
		list->AddLine({x, at.y}, {x, m_CurvesHigh.y}, thin);
	}
	const auto lines = [&](const auto& use) // Counted: far out a small step more can be the same number.
	{
		const float first = std::ceil(m_Lowest / values) * values;
		for (int i = 0; i < 400 && first + float(i) * values <= m_Highest; i++)
			use(first + float(i) * values);
	};
	lines(
		[&](float value)
		{
			const float y = std::floor(ToY(value)) + 0.5f;
			list->AddLine({at.x, y}, {m_CurvesHigh.x, y}, std::abs(value) < values / 100 ? strong : thin);
		});
	for (const auto& [from, to] : {std::pair{m_Left, ToX(m_Start)}, std::pair{ToX(m_End), m_CurvesHigh.x}})
		if (to > from)
			list->AddRectFilled(
				{std::max(from, m_Left), at.y}, {std::min(to, m_CurvesHigh.x), m_CurvesHigh.y}, IM_COL32(0, 0, 0, 84));

	if (m_Act == Act::None)
	{
		m_Over.reset();
		m_IsOverHandle = false;
		if (isHovered)
			FindUnderMouse();
	}
	DrawLines(list);
	DrawInLine(list);
	DrawPoints(list);

	PushFace(Face::Plain, 13.5f); // The numbers of the values, over all that.
	lines(
		[&](float value)
		{
			const float y = std::floor(ToY(value));
			if (y < at.y + Pixels(8) || y > m_CurvesHigh.y - Pixels(8))
				return;
			const std::string text = NumberText(std::abs(value) < values / 100 ? 0 : double(value), {});
			list->AddRectFilled({at.x, y - Pixels(8)}, {at.x + Pixels(8) + TextWidth(text), y + Pixels(8)},
				Fade(s_CanvasGround, 0.75f));
			TextIn(list, {at.x + Pixels(5), y - Pixels(8)}, {at.x + Pixels(80), y + Pixels(8)}, text, s_Colors.Faint);
		});
	PopFace();
	const float head = std::floor(ToX(m_Frame)) + 0.5f;
	if (head >= at.x && head < m_CurvesHigh.x)
		list->AddLine({head, at.y}, {head, m_CurvesHigh.y}, ColorOfHead(), Pixels(1.4f));
	if (m_Act == Act::Box && !m_IsInRows)
		DrawBox(list, m_Pressed, mouse);
	if (m_Act == Act::Move || m_Act == Act::Scale) // What goes on, and by how much.
	{
		const bool isAlongFrames =
			m_Along == Along::Frames || (m_Act == Act::Move && (m_IsInRows || (m_Along == Along::Both && Typed())));
		std::string text = m_Act == Act::Scale ? "Scale" : m_IsCopying ? "Duplicate" : "Move";
		text += isAlongFrames ? " along frames" : m_Along == Along::Values ? " along values" : "";
		if (!m_Number.empty())
			text += (m_Act == Act::Scale ? " by " : ": ") + m_Number;
		if (!m_IsHeld)
			text += m_Number.empty() ? "   Click: keep it. Esc: take it back. Or type a number"
									 : "   Enter: keep it. Esc: take it back";
		TextIn(list, {at.x + Pixels(60), m_CurvesHigh.y - Pixels(24)}, {m_CurvesHigh.x, m_CurvesHigh.y - Pixels(4)},
			text, s_Colors.Dim);
	}
	list->PopClipRect();

	const bool isAtHead = std::abs(mouse.x - head) < Pixels(4);
	if (m_Act != Act::None || !isActivated)
	{
		if (isHovered && m_Act == Act::None && m_Over)
			ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
		else if (isHovered && m_Act == Act::None && isAtHead)
			ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
		return;
	}
	m_IsInRows = false;
	if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle))
		Begin(Act::Pan, true);
	else if (ImGui::IsMouseClicked(ImGuiMouseButton_Right))
	{
		if (m_Over && !m_Chosen.Has(*m_Over))
		{
			m_Chosen.Clear();
			m_Chosen.Add(*m_Over);
		}
		m_IsMenuInRows = false;
		Open(Menu::Keys, mouse);
	}
	else if (!m_Over && isAtHead)
	{
		Begin(Act::Playhead, true);
		m_IsPlaying = false;
	}
	else
		PressKeys(false);
}

void TimelinePanel::DrawLines(ImDrawList* list)
{
	const ClipDoc& doc = m_Desk.Doc();
	std::vector<float> frames;
	std::vector<vec3> values;
	std::vector<ImVec2> line;
	for (const int joint : m_Joints)
		for (const JointPart part : s_JointParts)
		{
			std::vector<int> channels;
			for (const ChannelRef& ref : m_Shown)
				if (ref.Joint == joint && PartOf(ref.Channel) == part)
					channels.push_back(ref.Channel);
			if (channels.empty())
				continue;
			// Every few pixels, and at every key; just before one as well, where it may jump.
			frames.clear();
			for (float x = m_Left - Pixels(2); x <= m_Right + Pixels(3); x += Pixels(2.5f))
				frames.push_back(ToFrame(x));
			for (const int channel : channels)
				for (const CurveKey& key : doc.CurveOf({joint, channel}))
					if (const float frame = FrameOf(key.Seconds); frame >= m_From && frame <= m_To)
					{
						frames.push_back(frame);
						frames.push_back(frame - 0.002f);
					}
			std::ranges::sort(frames);
			values.clear();
			for (const float frame : frames)
				values.push_back(doc.ValuesOf(joint, part, SecondsOf(frame)));
			for (const int channel : channels)
			{
				const Curve& curve = doc.CurveOf({joint, channel});
				const bool isHot = m_Over && m_Over->On() == ChannelRef{joint, channel};
				const ImU32 axis = s_Colors.Axis(channel % 3),
							color = Fade(isHot ? Mixed(axis, s_Colors.Bright, 0.35f) : axis,
								(joint == m_Joints.back() ? 1.0f : 0.55f) *
									(m_LockedChannels.contains({joint, channel}) ? 0.4f : 1.0f));
				const auto draw = [&](float from, float to, float opacity)
				{
					line.clear();
					for (size_t i = 0; i < frames.size(); i++)
						if (frames[i] >= from && frames[i] <= to)
							line.push_back({ToX(frames[i]), ToY(values[i][channel % 3])});
					if (line.size() > 1)
						list->AddPolyline(line.data(), static_cast<int>(line.size()), Fade(color, opacity),
							Pixels(isHot ? 2.2f : 1.6f));
				};
				constexpr float far = 1e9f;
				if (curve.empty())
				{
					draw(-far, far, 0.4f);
					continue;
				}
				const float first = FrameOf(curve.front().Seconds), last = FrameOf(curve.back().Seconds);
				draw(-far, first, 0.35f); // Before the first key and after the last one it stands still.
				draw(first, last, 1);
				draw(last, far, 0.35f);
			}
		}
}

void TimelinePanel::DrawInLine(ImDrawList* list)
{
	for (const auto& [from, to] : m_InLine)
	{
		const auto place = [&](vec2 at)
		{ return ImVec2(std::floor(ToX(FrameOf(at.x))) + 0.5f, std::floor(ToY(at.y)) + 0.5f); };
		const ImVec2 a = place(from), b = place(to);
		list->AddLine(a, b, s_LineColor, Pixels(1.4f));
		list->AddCircle(b, Pixels(6.5f), s_LineColor, 0, Pixels(1.4f));
		NamePlace(b, "in line");
	}
}

void TimelinePanel::DrawPoints(ImDrawList* list)
{
	const ClipDoc& doc = m_Desk.Doc();
	const float each = (m_Right - m_Left) / (m_To - m_From);
	for (const bool isOnTop : {false, true}) // Chosen ones over the others, with their handles.
		for (const ChannelRef& channel : m_Shown)
		{
			const Curve& curve = doc.CurveOf(channel);
			const float opacity = m_LockedChannels.contains(channel) ? 0.4f
								  : channel.Joint == m_Joints.back() ? 1.0f
																	 : 0.55f;
			float before = -1e9f;
			for (size_t i = 0; i < curve.size(); i++)
			{
				const CurveKey& key = curve[i];
				const KeyRef ref{channel.Joint, channel.Channel, key.Seconds};
				const float frame = FrameOf(key.Seconds);
				const bool isChosen = m_Chosen.Has(ref), isHot = m_Over == ref && !m_IsOverHandle;
				if ((isChosen || isHot) != isOnTop)
					continue;
				const ImVec2 at(ToX(frame), ToY(key.Value));
				for (const bool isOut : {true, false})
					if (const std::optional<ImVec2> found = isChosen ? EndOfHandle(curve, i, isOut) : std::nullopt)
					{
						const ImVec2 end = *found;
						const HandleKind kind = HandleOf(curve, i, isOut)->IsStraight ? HandleKind::Vector
												: isOut                               ? key.Out
																					  : key.In;
						const ImU32 color =
							m_Over == ref && m_IsOverHandle && m_IsOutHandle == isOut ? s_Colors.Bright : s_HandleColor;
						list->AddLine(at, end, Fade(color, 0.8f), Pixels(1.4f));
						// Round: in one line with the other side. Square: each for itself.
						if (kind == HandleKind::Free || kind == HandleKind::Vector)
						{
							const float half = Pixels(3.6f);
							const ImVec2 low(end.x - half, end.y - half), high(end.x + half, end.y + half);
							list->AddRectFilled(low, high, s_CanvasGround);
							list->AddRect(low, high, color, 0, Pixels(1.5f));
						}
						else
						{
							list->AddCircleFilled(end, Pixels(4), s_CanvasGround);
							list->AddCircle(end, Pixels(4), color, 0, Pixels(1.5f));
						}
						NamePlace(end, std::format("handle {} {}", isOut ? "out" : "in", FrameText(frame)).c_str());
					}
				if (at.x < m_Left - Pixels(6) || at.x > m_Right + Pixels(6))
					continue;
				const float radius = isOnTop ? Pixels(4.2f) : std::clamp(each * 0.3f, Pixels(1.6f), Pixels(3.4f));
				if (!isOnTop && at.x - before < Pixels(2.2f)) // Closer than one can see.
					continue;
				before = at.x;
				const ImU32 axis = s_Colors.Axis(channel.Channel % 3);
				list->AddCircleFilled(at, radius + Pixels(1), Fade(s_CanvasGround, opacity));
				list->AddCircleFilled(at, radius,
					isChosen ? s_Colors.Bright : Fade(isHot ? Mixed(axis, s_Colors.Bright, 0.5f) : axis, opacity));
				if (isChosen)
					list->AddCircle(at, radius + Pixels(1.6f), s_Colors.AccentHot, 0, Pixels(1.6f));
				NamePlace(at, std::format("key {} {}", NameOfChannel(channel.Channel), FrameText(frame)).c_str());
			}
		}
	if (m_Over && !m_IsOverHandle && m_Act == Act::None)
		if (const CurveKey* key = doc.KeyOf(*m_Over))
			Hint(std::format("{}, {}\nFrame {}: {}", NameOf(m_Over->Joint), NameOfChannel(m_Over->Channel),
				FrameText(FrameOf(key->Seconds)), NumberText(double(key->Value), {})));
}

} // namespace Engine::Editor::Ui
