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

constexpr float HeaderHeight = 36;
constexpr float s_ShortName = 76; // Of the clip at the top, before its buttons make room.

bool HasRoomForClips(float room)
{
	return room > Pixels(620);
}
bool HasRoomForSide(float room)
{
	return room > Pixels(560);
}

} // namespace

void DrawKeyMark(ImDrawList* list, ImVec2 middle, float radius, KeyMark mark, ImU32 color)
{
	if (mark == KeyMark::None)
	{
		list->AddCircleFilled(middle, radius * 0.3f, color);
		return;
	}
	const ImVec2 corners[] = {{middle.x, middle.y - radius}, {middle.x + radius, middle.y},
		{middle.x, middle.y + radius}, {middle.x - radius, middle.y}};
	if (mark == KeyMark::Key)
		list->AddConvexPolyFilled(corners, 4, color);
	else
		list->AddPolyline(corners, 4, color, Pixels(1.2f), ImDrawFlags_Closed);
}

std::string FrameText(float frame)
{
	const float whole = std::round(frame);
	return std::abs(frame - whole) < 0.005f ? std::format("{:.0f}", whole + 0.0f) : std::format("{:.2f}", frame);
}

std::string CountText(size_t count, const char* one, const char* many)
{
	return std::format("{} {}", count, count == 1 ? one : many);
}

// --- time ---

float TimelinePanel::KeyFrame() const
{
	return m_IsPlaying ? std::min(std::round(m_Frame), Length()) : m_Frame;
}

void TimelinePanel::ForgetLoose()
{
	m_Loose.clear();
	m_LooseBefore.clear();
	m_IsNumberDragged = false;
}

bool TimelinePanel::Undo()
{
	if (!CanUndo())
		return false;
	m_Loose = m_LooseBefore.empty() ? Loose() : std::move(m_LooseBefore.back());
	if (!m_LooseBefore.empty())
		m_LooseBefore.pop_back();
	m_IsNumberDragged = false;
	m_Workspace.Say("Undone: a value that no key held");
	return true;
}

void TimelinePanel::Seek(float frame)
{
	if (std::abs(frame - m_Frame) < 1e-4f)
		return;
	m_Frame = frame;
	m_Workspace.StayAwake();
	if (m_Loose.empty())
		return;
	ForgetLoose();
	if (!m_IsPlaying)
		m_Workspace.Say("The loose pose is gone: no key was set for it");
}

void TimelinePanel::StopAt(float frame)
{
	m_IsPlaying = false;
	Seek(std::clamp(frame, 0.0f, Length()));
}

void TimelinePanel::Start(bool isForward)
{
	m_IsForward = isForward;
	m_IsPlaying = true;
	const bool isAtEnd =
		isForward ? m_Frame < m_Start || m_Frame >= m_End - 0.01f : m_Frame > m_End || m_Frame <= m_Start + 0.01f;
	if (isAtEnd)
		Seek(isForward ? m_Start : m_End);
	m_Workspace.StayAwake();
}

void TimelinePanel::Halt()
{
	if (m_IsPlaying)
		StopAt(KeyFrame());
}

void TimelinePanel::Play()
{
	const float span = m_End - m_Start;
	if (!m_IsPlaying || span < 1e-3f)
	{
		m_IsPlaying = false;
		return;
	}
	m_Workspace.StayAwake();
	float frame =
		m_Frame + (m_IsForward ? 1.0f : -1.0f) * float(m_Speed) * Rate() * std::min(ImGui::GetIO().DeltaTime, 0.25f);
	if (m_Loops)
		frame = m_Start + std::fmod(std::fmod(frame - m_Start, span) + span, span);
	else if (m_IsForward ? frame >= m_End : frame <= m_Start)
	{
		frame = m_IsForward ? m_End : m_Start;
		m_IsPlaying = false;
	}
	Seek(frame);
}

void TimelinePanel::ToNextKey(bool isForward)
{
	std::optional<float> best;
	for (const ChannelRef& channel : m_Shown)
		for (const CurveKey& key : m_Desk.Doc().CurveOf(channel))
			if (const float frame = FrameOf(key.Seconds); isForward
															  ? frame > m_Frame + 0.01f && frame < best.value_or(1e9f)
															  : frame < m_Frame - 0.01f && frame > best.value_or(-1e9f))
				best = frame;
	if (best)
		StopAt(*best);
}

void TimelinePanel::Rest()
{
	if (m_Act != Act::None)
		Finish(false);
	Halt();
	ForgetLoose();
}

// --- the frame ---

void TimelinePanel::Update(Workspace&)
{
	if (m_WasSeen && !m_IsSeen)
		Rest();
	m_WasSeen = std::exchange(m_IsSeen, false);
}

void TimelinePanel::FollowClip()
{
	// It may have got a file of its own, or be the model's again. For whoever looks at it, it is the same clip.
	if (const uint64_t opened = m_Desk.Opened(); std::exchange(m_Opened, opened) == opened && m_Clip)
		m_Clip = m_Desk.Clip();
	if (m_Revision == m_Desk.Revision() && m_Clip == m_Desk.Clip())
		return;
	m_Revision = m_Desk.Revision();
	m_Act = Act::None;
	m_InLine.clear();
	m_IsFieldDragged = false;
	if (!m_Desk.HasClip())
	{
		m_IsPlaying = false;
		m_Clip = {};
		m_Joints.clear();
		m_Chosen.Clear();
		m_Rows.clear();
		m_Shown.clear();
		ForgetLoose();
		return;
	}
	const std::vector<ClipDoc::Joint>& joints = m_Desk.Doc().Joints();
	m_Joints.clear();
	for (const std::string& name : m_JointNames)
		if (const int joint = m_Desk.Doc().Find(name); joint >= 0)
			m_Joints.push_back(joint);
	if (m_Clip != m_Desk.Clip())
	{
		if (m_Clip)
			m_LeftAt[m_Clip] = {m_Frame, m_Start, m_End};
		m_Clip = m_Desk.Clip();
		m_Chosen.Clear();
		m_HiddenChannels.clear();
		m_LockedChannels.clear();
		m_Picked.clear();
		ForgetLoose();
		m_RowsTop = 0;
		m_Frame = m_Start = 0;
		m_End = Length();
		if (const auto left = m_LeftAt.find(m_Clip); left != m_LeftAt.end()) // As it was left.
		{
			m_Frame = left->second.Frame;
			m_Start = left->second.Start;
			m_End = left->second.End;
		}
		m_LengthSeen = 0;
		// Those that were chosen stay, unless nothing of them moves here. Then it is the first one that turns, but not
		// the one all others hang on.
		const auto moves = [&](int joint)
		{
			return std::ranges::any_of(s_JointParts, [&](JointPart part) { return m_Desk.Doc().HasKeys(joint, part); });
		};
		if (std::ranges::none_of(m_Joints, moves))
		{
			std::optional<int> first;
			for (int joint = static_cast<int>(joints.size()) - 1; joint >= 0; joint--)
				if (joints[static_cast<size_t>(joint)].Parent >= 0 && m_Desk.Doc().HasKeys(joint, JointPart::Rotation))
					first = joint;
			if (first || (m_Joints.empty() && !joints.empty()))
				ChooseJoint(first.value_or(0), false);
		}
		m_WantsToFit = m_WantsToReveal = true;
	}
	const float length = Length();
	if (m_LengthSeen > 0 && (length != m_LengthSeen || Rate() != m_RateSeen))
	{
		const bool wasWhole = m_Start == 0 && m_End == m_LengthSeen;
		const float by = Rate() / m_RateSeen; // The same times in other frames.
		m_Frame *= by;
		m_Start *= by;
		m_End = wasWhole ? length : m_End * by;
		if (wasWhole)
			ShowRange();
	}
	m_LengthSeen = length;
	m_RateSeen = Rate();
	m_Start = std::clamp(m_Start, 0.0f, std::max(length - 1, 0.0f));
	m_End = std::clamp(m_End, m_Start + 1, length);
	m_Frame = std::clamp(m_Frame, 0.0f, length);
	std::erase_if(m_Loose, [&](const auto& one) { return static_cast<size_t>(one.first.first) >= joints.size(); });
	if (m_WantsToFit)
		ShowRange();
}

void TimelinePanel::Draw(Workspace&)
{
	m_IsSeen = true;
	// A number that is typed counts when its field is left, in that picture or the next. Until then nothing else comes
	// here.
	if (!m_Desk.HasClip() || ImGui::GetCurrentContext()->InputTextDeactivatedState.ID == 0)
		m_Desk.Follow();
	FollowClip();
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	if (m_Desk.HasClip())
	{
		Play();
		Gather();
		UseKeys();
	}
	DrawHeader();
	TakeChanges();
	const TimelineSettings& settings = m_Workspace.Settings().Timeline;
	const ImVec2 at = ImGui::GetCursorScreenPos(), room = ImGui::GetContentRegionAvail();
	if (room.y > Pixels(24) && room.x > Pixels(40))
	{
		const float clips = settings.Clips && HasRoomForClips(room.x)
								? std::floor(std::clamp(room.x * 0.15f, Pixels(170), Pixels(236)))
								: 0,
					side = settings.Side && HasRoomForSide(room.x) && m_Desk.Bones()
							   ? std::floor(std::clamp(room.x * 0.235f, Pixels(296), Pixels(360)))
							   : 0;
		const ImVec2 middle(at.x + clips, at.y), size(room.x - clips - side, room.y);
		if (clips > 0)
		{
			ImGui::SetCursorScreenPos(at);
			DrawClips({clips, room.y});
			TakeChanges();
		}
		// The side comes before the keys: a number that is typed there is for the frame that is shown, also when the
		// click that ends the typing goes to another one.
		if (side > 0)
		{
			ImGui::SetCursorScreenPos({at.x + room.x - side, at.y});
			DrawSide({side, room.y});
			TakeChanges();
		}
		if (m_Desk.HasClip())
			DrawKeys(middle, size);
		else
		{
			ImGui::SetCursorScreenPos(middle);
			DrawEmpty(size);
		}
	}
	ImGui::PopStyleVar();
	DrawPopups();
	if (m_Act != Act::None)
		m_Workspace.StayAwake();
}

// A click just now may have opened another clip or taken keys away. What comes next has to know.
void TimelinePanel::TakeChanges()
{
	FollowClip();
	if (m_Desk.HasClip())
		Gather();
}

void TimelinePanel::DrawEmpty(ImVec2 size)
{
	ImGui::PushStyleColor(ImGuiCol_ChildBg, s_CanvasGround);
	ImGui::BeginChild("no clip", size);
	ImGui::PopStyleColor();
	if (!m_Desk.Problem().empty())
		EmptyNote(Icon::Warning, "This clip cannot be shown", m_Desk.Problem().c_str());
	else if (!m_Desk.Bones())
		EmptyNote(Icon::Person, "No character is selected",
			"Click one in the viewport, or a model with a skeleton or an animation in the Content Browser");
	else
	{
		EmptyNote(Icon::Animation, "No clip is open", "Choose one at the left, or make a new one");
		const float width = Pixels(120);
		ImGui::SetCursorPos(
			{std::floor((size.x - width) / 2), std::min(std::floor(size.y / 2) + Pixels(44), size.y - Pixels(40))});
		if (Button("New Clip", Icon::Plus, {.IsEnabled = m_Workspace.IsEditing(), .IsFlat = false, .Width = width},
				"Makes an empty one for this character, in the folder Animations"))
			m_Desk.Create();
	}
	ImGui::EndChild();
}

// --- the bar with the playback ---

void TimelinePanel::DrawHeader()
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float wide = ImGui::GetContentRegionAvail().x, high = Pixels(HeaderHeight),
				y = at.y + std::floor((high - FieldHeight()) / 2), each = Pixels(27);
	list->AddRectFilled({at.x, at.y + high - 1}, {at.x + wide, at.y + high}, s_Colors.Line);
	TimelineSettings& settings = m_Workspace.Settings().Timeline;
	float x = at.x + Pixels(6);
	const auto button =
		[&](const char* id, Icon icon, std::string_view hint, const char* keys = nullptr, ButtonLook look = {})
	{
		ImGui::SetCursorScreenPos({x, y});
		if (look.Width <= 0)
			look.Width = each - Pixels(1);
		x += look.Width + Pixels(1);
		return Button(id, icon, look, hint, keys);
	};

	// Where there is no room for all of it the character, the clip's lock and the playback stay, and the rest goes in
	// this order: the range, which has its handles below the ruler as well, the speed, what else belongs to the clip
	// and is in its menu, the keys, the loop, the frame, and at last the outer buttons of the playback, which have
	// their keys.
	const bool isRoomy = wide > Pixels(1130);
	const float frame = Pixels(isRoomy ? 112.0f : 100.0f), ends = Pixels(isRoomy ? 128.0f : 112.0f), gap = Pixels(9),
				speed = Pixels(58),
				character = std::floor(std::clamp((wide - Pixels(300)) * 0.23f, Pixels(58), Pixels(190))),
				start = Pixels(6) + (HasRoomForClips(wide) ? each + Pixels(2) : 0) + character + gap,
				before = start + (m_Desk.HasClip() ? Pixels(8) + each : 0),
				roomy = start + (m_Desk.HasClip() ? Pixels(13 + s_ShortName) + 4 * each : 0);
	bool hasRange = true, hasSpeed = true, hasKeys = true, hasLoop = true, hasFrame = true;
	int buttons = 8; // Of the playback.
	const auto rest = [&]
	{
		return (hasFrame ? frame + gap : 0) + (hasRange ? ends + gap : 0) + (hasLoop ? each : 0) +
			   (hasSpeed ? speed : 0) + (hasLoop || hasSpeed ? gap : 0) + (hasKeys ? 2 * each + Pixels(18) + gap : 0) +
			   each;
	};
	const auto fits = [&](float left) { return left + float(buttons) * each + gap + rest() + Pixels(6) <= wide; };
	for (bool* part : {&hasRange, &hasSpeed})
		if (!fits(roomy))
			*part = false;
	for (bool* part : {&hasKeys, &hasLoop, &hasFrame})
		if (!fits(before))
			*part = false;
	while (buttons > 4 && !fits(before))
		buttons -= 2;
	const float played = float(buttons) * each,
				right = std::max(at.x + wide - Pixels(6) - rest(), at.x + before + played + gap),
				middle = std::floor(std::clamp(at.x + std::max((wide - played) / 2, roomy), at.x + before,
					std::max(at.x + before, right - gap - played)));

	if (HasRoomForClips(wide))
	{
		if (button("##clip list", Icon::List, "Show the clips", nullptr, {.IsOn = settings.Clips, .IsQuiet = true}))
			settings.Clips = !settings.Clips;
		x += Pixels(2);
	}
	DrawCharacterMenu(m_Desk, {x, y}, character, m_CharacterWords);
	DrawClipName(x + character + Pixels(8), middle - gap, y);

	const bool hasClip = m_Desk.HasClip();
	ImGui::BeginDisabled(!hasClip);
	x = middle;
	if (buttons > 6 && button("##to start", Icon::ToStart, "To the start", "Shift+Left"))
		StopAt(m_Start);
	if (buttons > 4 && button("##previous key", Icon::KeyBack, "To the key before", "Down"))
		ToNextKey(false);
	if (button("##frame back", Icon::FrameBack, "A frame back", "Left"))
		StopAt(std::ceil(m_Frame - 0.01f) - 1);
	const bool goesBack = m_IsPlaying && !m_IsForward, goesOn = m_IsPlaying && m_IsForward;
	if (button("##play backwards", goesBack ? Icon::Pause : Icon::PlayBack, goesBack ? "Pause" : "Play backwards",
			nullptr, {.IsOn = goesBack}))
		goesBack ? Halt() : Start(false);
	if (button("##play clip", goesOn ? Icon::Pause : Icon::Play, goesOn ? "Pause" : "Play", "Space", {.IsOn = goesOn}))
		goesOn ? Halt() : Start(true);
	if (button("##frame on", Icon::FrameOn, "A frame on", "Right"))
		StopAt(std::floor(m_Frame + 0.01f) + 1);
	if (buttons > 4 && button("##next key", Icon::KeyOn, "To the next key", "Up"))
		ToNextKey(true);
	if (buttons > 6 && button("##to end", Icon::ToEnd, "To the end", "Shift+Right"))
		StopAt(m_End);

	x = right;
	const float length = hasClip ? Length() : 1;
	// The word is part of the field's width.
	const auto field = [&](const char* id, const char* name, float width, double value, double low, double most,
						   const char* hint) -> std::optional<float>
	{
		const float word = name[0] ? TextWidth(name) + Pixels(6) : 0;
		TextIn(list, {x, y}, {x + word, y + FieldHeight()}, name, s_Colors.Dim);
		ImGui::SetCursorScreenPos({x + word, y});
		const Edit edit =
			NumberField(id, value, {.Low = low, .High = most, .Step = 0.5, .HasBar = false}, width - word);
		Hint(hint);
		x += width;
		return edit.IsChanged ? std::optional(float(value)) : std::nullopt;
	};
	if (hasFrame)
	{
		const double shown =
			m_IsPlaying ? std::floor(double(m_Frame) + 0.001) : std::round(double(m_Frame) * 100) / 100;
		if (const auto to = field("##frame", "Frame", frame, shown, 0, double(length), "The frame that is shown"))
			StopAt(*to);
		x += gap;
	}
	if (hasRange)
	{
		const float word = TextWidth("Range") + Pixels(6), half = std::floor((ends - word - Pixels(3)) / 2);
		if (const auto to = field("##range start", "Range", word + half, double(m_Start), 0, double(m_End - 1),
				"The first frame that is played"))
		{
			m_Start = std::clamp(*to, 0.0f, std::max(0.0f, m_End - 1));
			ShowRange();
		}
		x += Pixels(3);
		if (const auto to = field("##range end", "", half, double(m_End), double(m_Start + 1), double(length),
				"The last frame that is played"))
		{
			m_End = std::clamp(*to, std::min(m_Start + 1, length), length);
			ShowRange();
		}
		x += gap;
	}
	if (hasLoop && button("##loop", Icon::Loop, "Round and round", nullptr, {.IsOn = m_Loops}))
		m_Loops = !m_Loops;
	if (hasSpeed)
	{
		ImGui::SetCursorScreenPos({x, y});
		NumberField("##clip speed", m_Speed, {.Low = 0.05, .High = 4, .Step = 0.02, .HasBar = false, .Unit = "x"},
			speed - Pixels(2));
		Hint("How fast it is played here. Right-click: 1");
		if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
			m_Speed = 1;
		x += speed;
	}
	if (hasLoop || hasSpeed)
		x += gap;
	if (hasKeys)
	{
		if (button("##set key", Icon::Key, "Set a key here, for all that moves already or was changed", "I",
				{.Corners = ImDrawFlags_RoundLeft}))
			SetKeys(Insert::Moving);
		x -= Pixels(1);
		const ImVec2 below(x - each, y + FieldHeight() + Pixels(2));
		if (button("##key menu", Icon::Down, "What to set a key for", "K",
				{.Width = Pixels(18), .IconSize = 10, .Corners = ImDrawFlags_RoundRight}))
			Open(Menu::SetKey, below);
		if (button("##auto key", Icon::Record,
				m_HasAutoKeys
					? "Automatic keys are on: each change of a number sets a key at this frame"
					: "Automatic keys: while it is on, each change of a number sets a key at this frame.\nOff, "
					  "a changed number is gone as soon as the frame changes",
				nullptr, {.IsFlat = !m_HasAutoKeys, .IconColor = s_AutoKeyRed}))
			m_HasAutoKeys = !m_HasAutoKeys;
		if (m_HasAutoKeys)
			list->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), s_AutoKeyRed, Pixels(4), Pixels(1.5f));
		x += gap;
	}
	ImGui::EndDisabled();
	if (button("##timeline side", Icon::Drawer, "Show the character and its numbers", nullptr,
			{.IsOn = settings.Side, .IsQuiet = true}))
		settings.Side = !settings.Side;
	ImGui::SetCursorScreenPos({at.x, at.y + high});
}

void TimelinePanel::DrawClipName(float left, float right, float y)
{
	const AssetId clip = m_Desk.Clip();
	const AssetEntry* entry = m_Workspace.Edited.Assets().Find(clip);
	if (!m_Desk.HasClip() || !entry)
		return;
	const std::string name = entry->Name;
	const float room = right - left - Pixels(4), each = Pixels(27), wanted = TextWidth(name) + Pixels(28);
	// The name gets shorter first, then the last buttons go: the menu has them as well.
	int buttons = 4;
	while (buttons > 1 && std::min(wanted, Pixels(s_ShortName)) + float(buttons) * each > room)
		buttons--;
	float x = left;
	if (const float width = std::min(wanted, room - float(buttons) * each); width > Pixels(40))
	{
		ImDrawList* list = ImGui::GetWindowDrawList();
		DrawIcon(
			list, Icon::Animation, {x, y + std::floor((FieldHeight() - Pixels(15)) / 2)}, Pixels(15), s_Colors.Dim);
		TextIn(list, {x + Pixels(21), y}, {x + width, y + FieldHeight()}, name, s_Colors.Text);
		ImGui::SetCursorScreenPos({x, y});
		if (ImGui::InvisibleButton("clip name", {width, FieldHeight()}))
			m_Workspace.ShowAsset(clip);
		if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
			OpenMenuOf(clip);
		Hint(std::format("{}\nClick: show it in the Content Browser", entry->Path));
		x += width + Pixels(4);
	}
	const auto button = [&](const char* id, Icon icon, std::string_view hint, bool isEnabled = true, ImU32 color = 0)
	{
		ImGui::SetCursorScreenPos({x, y});
		x += each;
		return Button(id, icon,
			{.IsEnabled = isEnabled && m_Workspace.IsEditing(), .Width = each - Pixels(1), .IconColor = color}, hint);
	};
	const bool isLocked = m_Desk.IsLocked(clip);
	if (button("##lock clip", isLocked ? Icon::Lock : Icon::LockOpen,
			isLocked ? "Unlock the clip" : "Lock the clip, so that nothing changes it", true,
			isLocked ? 0 : s_Colors.Dim))
		m_Desk.SetLocked(clip, !isLocked);
	if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
		OpenMenuOf(clip);
	if (buttons > 1 && button("##duplicate clip", Icon::Duplicate, "Duplicate"))
		m_Desk.Duplicate(clip);
	if (buttons > 2 && button("##edit clip", Icon::Rename, "Name and length") && CanEdit(clip))
		Open(Menu::Edit, {x - each, y + FieldHeight() + Pixels(2)});
	const std::string stays = WhyItStays(clip);
	if (buttons > 3 && button("##delete clip", Icon::Trash, stays.empty() ? "Delete" : stays, stays.empty()))
		AskToDelete(clip);
}

// --- the clips ---

void TimelinePanel::DrawClips(ImVec2 size)
{
	ImGui::PushStyleColor(ImGuiCol_ChildBg, s_Colors.Side);
	const bool isSeen =
		ImGui::BeginChild("clips", size, 0, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
	ImGui::PopStyleColor();
	if (!isSeen)
	{
		ImGui::EndChild();
		return;
	}
	const ImVec2 at = ImGui::GetWindowPos();
	ImGui::GetWindowDrawList()->AddRectFilled({at.x + size.x - 1, at.y}, {at.x + size.x, at.y + size.y}, s_Colors.Line);
	const float each = Pixels(27);
	ImGui::SetCursorScreenPos({at.x + Pixels(6), at.y + Pixels(5)});
	SearchField("##find clip", "Search clips...", m_ClipWords, size.x - Pixels(13) - each);
	ImGui::SetCursorScreenPos({at.x + size.x - Pixels(5) - each, at.y + Pixels(5)});
	if (Button("##new clip", Icon::Plus,
			{.IsEnabled = m_Workspace.IsEditing() && m_Desk.Bones() != nullptr, .Width = each - Pixels(1)},
			"A new clip for this character, in the folder Animations"))
		m_Desk.Create();

	const float top = at.y + Pixels(10) + FieldHeight(), high = Pixels(25);
	ImGui::SetCursorScreenPos({at.x, top});
	if (ImGui::BeginChild("clip rows", {size.x - 1, at.y + size.y - top}))
	{
		// Headings are as high as rows, so that all that cannot be seen is passed over quickly.
		struct Line
		{
			const char* Heading = nullptr;
			const AnimationDesk::Listed* Clip = nullptr;
		};
		std::vector<Line> lines;
		const std::vector<AnimationDesk::ClipGroup> groups = m_Desk.Clips(); // A click may gather them anew.
		for (const AnimationDesk::ClipGroup& group : groups)
		{
			const size_t before = lines.size();
			for (const AnimationDesk::Listed& clip : group.Clips)
				if (HasWords(clip.Name, m_ClipWords))
				{
					if (lines.size() == before)
						lines.push_back({.Heading = group.Name});
					lines.push_back({.Clip = &clip});
				}
		}
		if (lines.empty())
		{
			ImGui::SetCursorPos({Pixels(10), Pixels(6)});
			ImGui::TextDisabled(groups.empty() ? "There is no clip yet" : "No clip is called that");
		}
		ImGuiListClipper clipper;
		clipper.Begin(static_cast<int>(lines.size()), high);
		while (clipper.Step())
			for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
			{
				const Line& line = lines[static_cast<size_t>(i)];
				if (line.Clip)
				{
					DrawClipRow(*line.Clip);
					continue;
				}
				const ImVec2 low = ImGui::GetCursorScreenPos();
				const float wide = ImGui::GetContentRegionAvail().x;
				PushFace(Face::Plain, s_SmallTextSize);
				TextIn(ImGui::GetWindowDrawList(), {low.x + Pixels(10), low.y}, {low.x + wide, low.y + high},
					line.Heading, s_Colors.Faint);
				PopFace();
				ImGui::Dummy({wide, high});
			}
	}
	ImGui::EndChild();
	ImGui::EndChild();
}

void TimelinePanel::DrawClipRow(const AnimationDesk::Listed& clip)
{
	const ImVec2 low = ImGui::GetCursorScreenPos();
	const float wide = ImGui::GetContentRegionAvail().x, high = Pixels(25), lock = Pixels(22);
	const ImVec2 end(low.x + wide, low.y + high);
	ImDrawList* list = ImGui::GetWindowDrawList();
	ImGui::PushID(clip.Asset.ToText().c_str());
	if (ImGui::InvisibleButton("clip", {std::max(1.0f, wide - lock), high}))
		m_Desk.Open(clip.Asset);
	NameItem(ImGui::GetItemID(), ("clip " + clip.Name).c_str());
	if (const AssetEntry* entry = m_Workspace.Edited.Assets().Find(clip.Asset))
		Hint(std::format("{}\n{}", clip.Name, entry->Path));
	const bool isOn = clip.Asset == m_Desk.Clip(), isLocked = m_Desk.IsLocked(clip.Asset),
			   isHot = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(low, end);
	if (isHot && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
		OpenMenuOf(clip.Asset);
	if (ImGui::BeginDragDropSource())
	{
		ImGui::SetDragDropPayload(s_AssetPayload, &clip.Asset, sizeof(clip.Asset));
		ImGui::TextUnformatted(clip.Name.c_str());
		ImGui::EndDragDropSource();
	}
	if (isOn)
		DrawSelectedRow(list, low, end, m_Workspace.InUse == PanelId::Timeline);
	else if (isHot)
		list->AddRectFilled(low, end, s_Colors.Hover);
	TextIn(list, {low.x + Pixels(10), low.y}, {end.x - (isLocked || isHot ? lock : Pixels(6)), end.y}, clip.Name,
		isOn || isHot ? s_Colors.Bright : s_Colors.Text);
	ImGui::SetCursorScreenPos({end.x - lock, low.y});
	ImGui::BeginDisabled(!m_Workspace.IsEditing());
	if (ImGui::InvisibleButton("lock", {lock, high}))
		m_Desk.SetLocked(clip.Asset, !isLocked);
	ImGui::EndDisabled();
	NameItem(ImGui::GetItemID(), ("lock clip " + clip.Name).c_str());
	Hint(isLocked ? "Unlock it" : "Lock it");
	if (isLocked || isHot)
		DrawIcon(list, isLocked ? Icon::Lock : Icon::LockOpen,
			{end.x - lock + Pixels(3), low.y + std::floor((high - Pixels(13)) / 2)}, Pixels(13),
			ImGui::IsItemHovered() ? s_Colors.Bright
			: isLocked             ? s_Colors.Text
								   : s_Colors.Faint);
	ImGui::SetCursorScreenPos({low.x, end.y});
	ImGui::PopID();
}

void TimelinePanel::OpenMenuOf(AssetId clip)
{
	m_MenuClip = clip;
	Open(Menu::Clip, ImGui::GetIO().MousePos);
}

} // namespace Engine::Editor::Ui
