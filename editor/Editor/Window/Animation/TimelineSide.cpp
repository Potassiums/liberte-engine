// The right side of the Timeline: the character in the pose of the frame, and the numbers of the chosen joint.
#include "Editor/Window/Animation/TimelinePanel.h"
#include "Editor/Window/CanvasLook.h"
#include "Editor/Window/ItemBook.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>

namespace Engine::Editor::Ui
{

void TimelinePanel::DrawSide(ImVec2 size)
{
	ImGui::PushStyleColor(ImGuiCol_ChildBg, s_Colors.Panel);
	const bool isSeen =
		ImGui::BeginChild("character side", size, 0, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
	ImGui::PopStyleColor();
	if (isSeen)
	{
		const ImVec2 at = ImGui::GetWindowPos();
		ImGui::GetWindowDrawList()->AddRectFilled(at, {at.x + 1, at.y + size.y}, s_Colors.Line);
		const float padding = Pixels(7),
					numbers = m_Desk.HasClip() && !m_Joints.empty() ? Pixels(27) + 3 * Pixels(29) + Pixels(4) : 0,
					high = size.y - numbers - 2 * padding;
		if (high > Pixels(50))
			DrawPicture({at.x + padding, at.y + padding}, {size.x - 2 * padding, high});
		if (numbers > 0)
			DrawNumbers({at.x + padding, at.y + size.y - numbers}, size.x - 2 * padding);
	}
	ImGui::EndChild();
}

void TimelinePanel::DrawPicture(ImVec2 at, ImVec2 size)
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImGuiIO& io = ImGui::GetIO();
	const ImVec2 end(at.x + size.x, at.y + size.y);
	ImGui::SetCursorScreenPos(at);
	ImGui::SetNextItemAllowOverlap();
	ImGui::InvisibleButton("character picture", size,
		ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
	NameItem(ImGui::GetItemID(), "character picture");
	const bool isHovered = ImGui::IsItemHovered(), isActive = ImGui::IsItemActive();
	if (ImGui::IsItemActivated())
		m_WasTurned = false;
	const int button = ImGui::IsMouseDown(ImGuiMouseButton_Left)    ? ImGuiMouseButton_Left
					   : ImGui::IsMouseDown(ImGuiMouseButton_Right) ? ImGuiMouseButton_Right
																	: ImGuiMouseButton_Middle;
	if (isActive && ImGui::IsMouseDragPastThreshold(button, Pixels(3)))
		m_WasTurned = true;
	if (isActive && m_WasTurned && button == ImGuiMouseButton_Left)
	{
		m_Look.Yaw =
			std::remainder(m_Look.Yaw + io.MouseDelta.x * 0.011f / ThemeScale(), 2 * std::numbers::pi_v<float>);
		m_Look.Pitch = std::clamp(m_Look.Pitch + io.MouseDelta.y * 0.011f / ThemeScale(), -1.45f, 1.45f);
	}
	else if (isActive && m_WasTurned)
		m_Look.Shift =
			glm::clamp(m_Look.Shift + vec2(-io.MouseDelta.x, io.MouseDelta.y) / size.y, vec2(-3.0f), vec2(3.0f));
	if (isHovered)
	{
		ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
		if (io.MouseWheel != 0)
			m_Look.Away = std::clamp(m_Look.Away * std::pow(0.88f, io.MouseWheel), 0.12f, 3.0f);
		if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
			m_Look = {};
	}

	list->AddRectFilled(at, end, s_Colors.Well, Pixels(4));
	const std::vector<mat4> places = m_Desk.PoseAt(SecondsOf(m_Frame), m_Loose);
	if (const ImTextureID picture = m_Pictures.Wish(CharacterPictures::Shot::Timeline, m_Desk, places, m_Look,
			{static_cast<uint32_t>(size.x), static_cast<uint32_t>(size.y)});
		picture != ImTextureID_Invalid)
		list->AddImageRounded(ImTextureRef(picture), at, end, {0, 0}, {1, 1}, IM_COL32_WHITE, Pixels(4));
	if (m_HasBones && m_Desk.HasClip())
		DrawBones(at, size, places, isHovered);

	if (!m_Loose.empty()) // A pose that no key holds says so where it is seen.
	{
		list->AddRect(at, end, s_LooseColor, Pixels(4), Pixels(1.5f));
		const char* text = "Loose pose: no key holds it";
		const float wide = TextWidth(text) + Pixels(18), left = std::floor(at.x + (size.x - wide) / 2),
					top = end.y - Pixels(30);
		list->AddRectFilled({left, top}, {left + wide, top + Pixels(22)}, IM_COL32(46, 34, 16, 235), Pixels(4));
		list->AddRect({left, top}, {left + wide, top + Pixels(22)}, Fade(s_LooseColor, 0.7f), Pixels(4));
		TextIn(list, {left, top}, {left + wide, top + Pixels(22)}, text, s_LooseColor, 0.5f);
	}
	else
		list->AddRect(at, end, m_HasAutoKeys ? Fade(s_AutoKeyRed, 0.8f) : s_Colors.Edge, Pixels(4), 1);
	ImGui::SetCursorScreenPos({end.x - Pixels(28), at.y + Pixels(4)});
	if (Button("##show joints", Icon::Axes,
			{.IsOn = m_HasBones, .IsQuiet = true, .Width = Pixels(24), .Height = Pixels(24), .IconSize = 14},
			"Show the joints; click one to choose it"))
		m_HasBones = !m_HasBones;
}

void TimelinePanel::DrawBones(ImVec2 at, ImVec2 size, const std::vector<mat4>& places, bool isHovered)
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImGuiIO& io = ImGui::GetIO();
	const std::vector<SkeletonJoint>& bones = m_Desk.Bones()->Joints;
	std::vector<std::optional<ImVec2>> points(bones.size());
	int near = -1;
	float closest = Pixels(11);
	const bool canChoose = isHovered && !(ImGui::IsItemActive() && m_WasTurned);
	for (size_t i = 0; i < bones.size() && i < places.size(); i++)
	{
		const std::optional<vec2> point = m_Pictures.PlaceOf(CharacterPictures::Shot::Timeline, vec3(places[i][3]));
		if (!point)
			continue;
		points[i] = ImVec2(at.x + point->x * size.x, at.y + point->y * size.y);
		// The first one is the ground under it, and hides nothing: it is chosen in the list.
		if (const float off = DistanceOf(*points[i], io.MousePos);
			canChoose && bones[i].Parent >= 0 && m_Desk.InClip(static_cast<int>(i)) >= 0 && off < closest)
		{
			closest = off;
			near = static_cast<int>(i);
		}
	}
	list->PushClipRect(at, {at.x + size.x, at.y + size.y}, true);
	const ImU32 quiet = IM_COL32(210, 216, 224, 120);
	for (size_t i = 0; i < bones.size(); i++)
	{
		if (!points[i])
			continue;
		const int parent = bones[i].Parent;
		if (parent >= 0 && bones[static_cast<size_t>(parent)].Parent >= 0 && points[static_cast<size_t>(parent)])
			list->AddLine(*points[static_cast<size_t>(parent)], *points[i], Fade(quiet, 0.6f), Pixels(1));
		const bool isChosen = std::ranges::find(m_Joints, m_Desk.InClip(static_cast<int>(i))) != m_Joints.end(),
				   isNear = static_cast<int>(i) == near;
		if (parent < 0 && !isChosen)
			continue;
		list->AddCircleFilled(*points[i],
			Pixels(isChosen ? 4.0f
				   : isNear ? 3.5f
							: 1.7f),
			isChosen ? s_Colors.AccentHot
			: isNear ? s_Colors.Bright
					 : quiet);
		if (isChosen)
			list->AddCircle(*points[i], Pixels(6), s_Colors.AccentHot, 0, Pixels(1.3f));
		if (at.x < points[i]->x && points[i]->x < at.x + size.x)
			NamePlace(*points[i], ("bone " + bones[i].Name).c_str());
	}
	list->PopClipRect();
	if (near < 0)
		return;
	const int joint = m_Desk.InClip(near);
	if (!ImGui::IsItemActive())
		Hint(NameOf(joint));
	if (ImGui::IsItemDeactivated() && !m_WasTurned)
	{
		ChooseJoint(joint, io.KeyShift || io.KeyCtrl);
		m_WantsToReveal = true;
	}
}

// --- the numbers ---

void TimelinePanel::DrawNumbers(ImVec2 at, float width)
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const int joint = m_Joints.back();
	const float head = Pixels(27), high = Pixels(29), names = Pixels(64), cell = std::floor((width - names) / 3);
	const std::string more = m_Joints.size() > 1 ? std::format("and {} more", m_Joints.size() - 1) : "";
	PushFace(Face::Strong, s_TextSize);
	TextIn(list, at, {at.x + width - (more.empty() ? 0 : TextWidth(more) + Pixels(6)), at.y + head}, NameOf(joint),
		s_Colors.Bright);
	PopFace();
	if (!more.empty())
		TextIn(list, {at.x + width - TextWidth(more), at.y}, {at.x + width, at.y + head}, more, s_Colors.Dim);
	for (const JointPart part : s_JointParts)
	{
		const float y = at.y + head + float(part) * high + std::floor((high - FieldHeight()) / 2);
		TextIn(list, {at.x, y}, {at.x + names, y + FieldHeight()}, Editor::NameOf(part),
			IsLoose(joint, part) ? s_LooseColor : s_Colors.Dim);
		for (int axis = 0; axis < 3; axis++)
		{
			const float x = at.x + names + float(axis) * cell;
			const int channel = static_cast<int>(part) * 3 + axis;
			ImGui::PushID(channel);
			DrawNumber(joint, channel, {x, y}, cell - Pixels(17), NumbersOf(joint, part));
			DrawMark(joint, channel, {x + cell - Pixels(17), y}, Pixels(17));
			ImGui::PopID();
		}
	}
}

void TimelinePanel::DrawNumber(int joint, int channel, ImVec2 at, float width, vec3 values)
{
	const JointPart part = PartOf(channel);
	const int axis = channel % 3;
	const bool isLoose = IsLoose(joint, part), isLocked = IsLocked(joint, part);
	double value = double(values[axis]);
	ImGui::SetCursorScreenPos(at);
	ImGui::BeginDisabled(isLocked || !m_Desk.CanChange());
	const Edit edit = NumberField("##number", value,
		{.Step = part == JointPart::Rotation   ? 0.5
				 : part == JointPart::Position ? 0.002
											   : 0.01,
			.HasBar = false,
			.Axis = s_Colors.Axis(axis)},
		width);
	ImGui::EndDisabled();
	NameItem(ImGui::GetItemID(), std::format("value {}", NameOfChannel(channel)).c_str());
	static constexpr const char* notes[] = {
		"Metres, from the joint it hangs on", "Degrees, from how the joint rests in the model", "1 is as in the model"};
	Hint(std::format("{} of {}\n{}{}", NameOfChannel(channel), NameOf(joint), notes[static_cast<size_t>(part)],
		isLocked  ? "\nLocked in the list of curves"
		: isLoose ? "\nChanged, but no key holds it"
				  : ""));
	if (isLoose)
		ImGui::GetWindowDrawList()->AddRect(
			ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), s_LooseColor, Pixels(3), Pixels(1.2f));
	if (edit.IsTakenBack)
	{
		m_Desk.TakeBack();
		m_Loose = m_LooseThen.Now;
		m_LooseBefore = m_LooseThen.Before;
		m_LooseAt = m_LooseThen.At;
		m_IsNumberDragged = false;
		return;
	}
	if (!edit)
		return;
	Halt(); // The number is of the frame that was seen when it was changed.
	const bool isFirst = !std::exchange(m_IsNumberDragged, true);
	if (isFirst)
		m_LooseThen = {m_Loose, m_LooseBefore, m_LooseAt};
	values[axis] = float(value);
	if (m_HasAutoKeys)
	{
		ClipDoc now = m_Desk.Doc();
		if (edit.IsChanged)
			now.SetKey(joint, part, SecondsOf(m_Frame), values);
		if (edit.IsDone)
			Commit(std::move(now),
				std::format("Key {}: {} at {}", NameOf(joint), Editor::NameOf(part), FrameText(m_Frame)));
		else
			m_Desk.Show(std::move(now));
		if (m_Loose.erase({joint, part})) // A key holds it now.
			m_LooseBefore.clear();
	}
	else if (edit.IsChanged)
	{
		if (isFirst)
			m_LooseBefore.push_back(m_Loose);
		m_Loose[{joint, part}] = values;
		m_LooseAt = m_Workspace.Edited.GetHistory().Position();
	}
	if (edit.IsDone)
		m_IsNumberDragged = false;
}

// Whether there is a key here, and the button that sets or deletes one.
void TimelinePanel::DrawMark(int joint, int channel, ImVec2 at, float width)
{
	const JointPart part = PartOf(channel);
	const bool isLoose = IsLoose(joint, part);
	const ClipDoc& doc = m_Desk.Doc();
	const KeyMark mark = doc.KeyAt({joint, channel}, SecondsOf(m_Frame)) ? KeyMark::Key
						 : !doc.CurveOf({joint, channel}).empty()        ? KeyMark::Moves
																		 : KeyMark::None;
	ImGui::SetCursorScreenPos(at);
	ImGui::BeginDisabled(IsLocked(joint, part) || !m_Desk.CanChange());
	const bool isPressed = ImGui::InvisibleButton("mark", {width, FieldHeight()});
	ImGui::EndDisabled();
	NameItem(ImGui::GetItemID(), std::format("key here {}", NameOfChannel(channel)).c_str());
	Hint(isLoose                  ? "Changed, and no key holds it\nClick: set a key"
		 : mark == KeyMark::Key   ? "It has a key at this frame\nClick: delete it"
		 : mark == KeyMark::Moves ? "It moves, and has no key at this frame\nClick: set one"
								  : "It stands still: it has no key in the whole clip\nClick: set one");
	DrawKeyMark(ImGui::GetWindowDrawList(), {at.x + width / 2 - Pixels(1), at.y + FieldHeight() / 2}, Pixels(4.7f),
		mark,
		isLoose                  ? s_LooseColor
		: mark == KeyMark::Key   ? s_Colors.AccentHot
		: ImGui::IsItemHovered() ? s_Colors.Bright
		: mark == KeyMark::Moves ? s_Colors.Dim
								 : s_Colors.Faint);
	if (!isPressed)
		return;
	if (mark == KeyMark::Key && !isLoose)
		RemoveKeysHere(part);
	else
		SetKeys(static_cast<Insert>(static_cast<int>(Insert::Position) + static_cast<int>(part)));
}

} // namespace Engine::Editor::Ui
