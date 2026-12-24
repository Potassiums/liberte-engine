// What the mouse and the keyboard do with keys, and the menus that do the same.
#include "Editor/Window/Animation/TimelinePanel.h"
#include "Editor/Window/CanvasLook.h"
#include "Editor/Window/ItemBook.h"

#include <imgui_internal.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

template <class Kind>
struct Choice
{
	Kind Which;
	const char* Name;
	const char* Note;
};

constexpr Choice<KeyWay> s_Ways[] = {
	{KeyWay::Constant, "Constant", "It stays until the next key and jumps there"},
	{KeyWay::Linear, "Linear", "Straight to the next key"},
	{KeyWay::Curve, "Curve", "Along the handles of both keys"},
	{KeyWay::Turn, "Turn", "The shortest turn to the next key. X, Y and Z have their keys at the same frames"},
};
constexpr Choice<HandleKind> s_Handles[] = {
	{HandleKind::Auto, "Auto", "Smooth"},
	{HandleKind::AutoClamped, "Auto Clamped", "Smooth, and never beyond the keys beside it"},
	{HandleKind::Vector, "Vector", "Points at the key beside it"},
	{HandleKind::Flat, "Flat", "Level"},
	{HandleKind::Aligned, "Aligned", "Laid by hand, in one line with the other handle"},
	{HandleKind::Free, "Free", "Laid by hand, each for itself"},
};

const char* IdOfMenu(int menu)
{
	static constexpr const char* ids[] = {
		"", "set a key", "keys", "way to the next key", "handles", "fewer keys", "clip", "length"};
	return ids[menu];
}

} // namespace

const char* NameOf(KeyWay way)
{
	return std::ranges::find(s_Ways, way, &Choice<KeyWay>::Which)->Name;
}
const char* NameOf(HandleKind kind)
{
	return std::ranges::find(s_Handles, kind, &Choice<HandleKind>::Which)->Name;
}

// --- the mouse ---

float TimelinePanel::Snapped(float frame) const
{
	return m_Workspace.Settings().Timeline.Snap != ImGui::GetIO().KeyCtrl ? std::round(frame) : frame;
}

void TimelinePanel::Begin(Act act, bool isHeld)
{
	m_Act = act;
	m_IsHeld = isHeld;
	m_Along = Along::Both;
	m_IsCopying = m_HasMoved = false;
	m_Number.clear();
	m_Pressed = m_LastMouse = ImGui::GetIO().MousePos;
	m_Before = m_Desk.Doc();
	m_ChosenBefore = m_Chosen;
}

// The left button went down on the curves, or on the rows of keys.
void TimelinePanel::PressKeys(bool isInRows)
{
	const ImGuiIO& io = ImGui::GetIO();
	Begin(Act::Press, true);
	m_IsInRows = isInRows;
	m_IsMore = io.KeyShift;
	m_IsLess = io.KeyCtrl && !io.KeyShift;
	m_Hit.clear();
	if (isInRows)
	{
		m_Over.reset();
		m_IsOverHandle = false;
		m_Hit = KeysUnderRows();
	}
	else if (m_Over)
		m_Hit.push_back(*m_Over);
	if (m_IsOverHandle)
	{
		m_Act = CanEdit() ? Act::Handle : Act::None;
		return;
	}
	m_WasChosen = !m_Hit.empty() && std::ranges::all_of(m_Hit, [&](const KeyRef& key) { return m_Chosen.Has(key); });
	if (m_Hit.empty())
	{
		m_Over.reset();
		return;
	}
	m_Over = m_Hit.front();
	if (m_WasChosen) // With Shift it is taken out when the button is let go, unless it was dragged.
		return;
	if (!m_IsMore)
		m_Chosen.Clear();
	for (const KeyRef& key : m_Hit)
		m_Chosen.Add(key);
	m_ChosenBefore = m_Chosen;
}

void TimelinePanel::Zoom(float frames, float values, float aboutFrame, float aboutValue)
{
	if (const float now = (m_To - m_From) * frames; now > 1 && now < 20000)
	{
		m_From = aboutFrame - (aboutFrame - m_From) * frames;
		m_To = aboutFrame + (m_To - aboutFrame) * frames;
	}
	// Large values have no digits left for a small part of them.
	const float least = std::max(1e-5f, 1e-5f * std::max(std::abs(m_Lowest), std::abs(m_Highest)));
	if (const float now = (m_Highest - m_Lowest) * values; (values > 1 || now > least) && now < 1e6f)
	{
		m_Lowest = aboutValue - (aboutValue - m_Lowest) * values;
		m_Highest = aboutValue + (m_Highest - aboutValue) * values;
	}
}

void TimelinePanel::TurnWheel(bool hasValues)
{
	const ImGuiIO& io = ImGui::GetIO();
	ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
	ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelX);
	const float turn = io.MouseWheel != 0 ? io.MouseWheel : io.MouseWheelH;
	if (turn == 0 || (m_Act != Act::None && m_Act != Act::Pan)) // What is dragged stays under the mouse.
		return;
	if (io.KeyCtrl)
	{
		const float by = turn * 0.08f * (m_To - m_From);
		m_From -= by;
		m_To -= by;
	}
	else if (io.KeyShift && !hasValues)
		m_RowsTop -= turn * Pixels(22);
	else if (io.KeyShift)
	{
		const float by = turn * 0.08f * (m_Highest - m_Lowest);
		m_Lowest += by;
		m_Highest += by;
	}
	else
	{
		const float by = std::pow(0.87f, turn);
		Zoom(by, hasValues ? by : 1, ToFrame(io.MousePos.x), hasValues ? ToValue(io.MousePos.y) : 0);
	}
}

// Digits, a point, and a minus that turns it round: as in Blender, while keys follow the mouse.
void TimelinePanel::TypeNumber()
{
	if (ImGui::GetIO().KeyCtrl)
		return;
	const auto isHit = [](ImGuiKey key) { return ImGui::IsKeyPressed(key, false); };
	for (int digit = 0; digit < 10; digit++)
		if (isHit(static_cast<ImGuiKey>(ImGuiKey_0 + digit)) || isHit(static_cast<ImGuiKey>(ImGuiKey_Keypad0 + digit)))
			m_Number += static_cast<char>('0' + digit);
	if ((isHit(ImGuiKey_Period) || isHit(ImGuiKey_Comma) || isHit(ImGuiKey_KeypadDecimal)) &&
		m_Number.find('.') == std::string::npos)
		m_Number += '.';
	if (isHit(ImGuiKey_Minus) || isHit(ImGuiKey_KeypadSubtract))
	{
		if (m_Number.starts_with('-'))
			m_Number.erase(0, 1);
		else
			m_Number.insert(0, "-");
	}
	if (ImGui::IsKeyPressed(ImGuiKey_Backspace) && !m_Number.empty())
		m_Number.pop_back();
}

std::optional<float> TimelinePanel::Typed() const
{
	if (m_Number.find_first_of("0123456789") == std::string::npos)
		return {};
	float number = 0;
	std::from_chars(m_Number.data(), m_Number.data() + m_Number.size(), number);
	return number;
}

// The keys as they are to be now: worked out anew from how they were, for as long as it lasts.
void TimelinePanel::ChangeKeys()
{
	const ImGuiIO& io = ImGui::GetIO();
	const ImVec2 mouse = io.MousePos;
	ClipDoc now = m_Before;
	if (m_Act == Act::Handle)
	{
		const CurveKey* key = now.KeyOf(*m_Over);
		if (!key)
			return;
		// How much of a value is as long on the screen as a second is.
		const float steepness =
			(m_Highest - m_Lowest) / (m_CurvesHigh.y - m_CurvesLow.y) * (m_Right - m_Left) / (m_To - m_From) * Rate();
		now.MoveHandle(*m_Over, m_IsOutHandle,
			{SecondsOf(ToFrame(mouse.x)) - key->Seconds, ToValue(mouse.y) - key->Value}, steepness);
		m_Desk.Show(std::move(now));
		return;
	}
	// Both ways, or only one: as X or Y say, or with Shift as it goes further.
	Along along = m_IsInRows ? Along::Frames : m_Along;
	if (along == Along::Both && io.KeyShift && m_Act == Act::Move && !m_IsCopying)
		along = std::abs(mouse.x - m_Pressed.x) >= std::abs(mouse.y - m_Pressed.y) ? Along::Frames : Along::Values;
	// A number in place of the mouse is taken as it is, not snapped. It moves along the frames, if nothing else was
	// said.
	const std::optional<float> number = Typed();
	if (number && along == Along::Both && m_Act == Act::Move)
		along = Along::Frames;
	const bool hasFrames = along != Along::Values, hasValues = along != Along::Frames;
	const auto snapped = [&](float seconds) { return number ? seconds : SecondsOf(Snapped(FrameOf(seconds))); };
	if (m_Act == Act::Move)
	{
		const float bySeconds = !hasFrames ? 0 : SecondsOf(number ? *number : ToFrame(mouse.x) - ToFrame(m_Pressed.x)),
					byValue = !hasValues ? 0
							  : number   ? *number
										 : ToValue(mouse.y) - ToValue(m_Pressed.y);
		m_Chosen = now.Move(
			m_ChosenBefore,
			[&](const KeyRef&, float& seconds, float& value)
			{
				if (hasFrames)
					seconds = snapped(seconds + bySeconds);
				value += byValue;
			},
			m_IsCopying);
	}
	else
	{
		// About the middle of them, by how far the mouse is from it now against how far it was; in the rows about the
		// playhead.
		float first = std::numeric_limits<float>::max(), last = -first, low = first, high = -first;
		for (const KeyRef& ref : m_ChosenBefore.All())
			if (const CurveKey* key = now.KeyOf(ref))
			{
				first = std::min(first, key->Seconds);
				last = std::max(last, key->Seconds);
				low = std::min(low, key->Value);
				high = std::max(high, key->Value);
			}
		const float aboutSeconds = m_IsInRows ? SecondsOf(m_Frame) : (first + last) / 2, aboutValue = (low + high) / 2;
		const ImVec2 about(ToX(FrameOf(aboutSeconds)), m_IsInRows ? m_Pressed.y : ToY(aboutValue)),
			to(mouse.x, m_IsInRows ? m_Pressed.y : mouse.y);
		const float was = std::max(Pixels(8), DistanceOf(m_Pressed, about)),
					side = (to.x - about.x) * (m_Pressed.x - about.x) + (to.y - about.y) * (m_Pressed.y - about.y) < 0
							   ? -1.0f
							   : 1.0f,
					by = number ? *number : side * DistanceOf(to, about) / was;
		m_Chosen = now.Scale(m_ChosenBefore, aboutSeconds, hasFrames ? by : 1, aboutValue, hasValues ? by : 1,
			hasFrames ? std::function<float(float)>(snapped) : nullptr);
	}
	m_Desk.Show(std::move(now));
}

void TimelinePanel::Finish(bool isKept)
{
	// What owned the mouse keeps it for the rest of this picture: the click that ended it is for nothing else.
	const Act was = std::exchange(m_Act, Act::None);
	if (was == Act::Box && !isKept)
		m_Chosen = m_ChosenBefore;
	if (was != Act::Move && was != Act::Scale && was != Act::Handle)
		return;
	if (!isKept || !m_HasMoved)
	{
		m_Desk.TakeBack();
		m_Chosen = m_ChosenBefore;
		return;
	}
	if (was == Act::Handle)
		return Commit(m_Desk.Doc(), std::format("Handle of {}", NameOfChosen()));
	Commit(m_Desk.Doc(),
		std::format("{} {}: {}",
			was == Act::Scale ? "Scale"
			: m_IsCopying     ? "Duplicate"
							  : "Move",
			m_Chosen.Count() == 1 ? "a key" : CountText(m_Chosen.Count(), "key", "keys"), NameOfChosen()));
}

void TimelinePanel::UseMouse()
{
	if (m_Act == Act::None)
		return;
	const ImGuiIO& io = ImGui::GetIO();
	const ImVec2 mouse = io.MousePos;
	const bool isFar = std::abs(mouse.x - m_Pressed.x) > Pixels(3) || std::abs(mouse.y - m_Pressed.y) > Pixels(3);
	if (!m_IsHeld) // It follows the mouse with no button down: nothing else is to take the click that ends it.
	{
		ImGuiWindow* window = ImGui::GetCurrentWindow();
		ImGui::SetActiveID(window->GetID("##following"), window);
	}
	if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
		(m_Act != Act::Pan && ImGui::IsMouseClicked(ImGuiMouseButton_Right)))
		return Finish(false);
	switch (m_Act)
	{
	case Act::Press:
		if (isFar)
		{
			m_Act = !m_Over ? Act::Box : CanEdit() ? Act::Move : Act::None;
			if (m_Act == Act::Move)
				Halt();
		}
		else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
			EndPress();
		break;
	case Act::Box:
		ChooseInBox();
		if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
			m_Act = Act::None;
		break;
	case Act::Move:
	case Act::Scale:
		if (!m_IsHeld)
		{
			if (ImGui::IsKeyPressed(ImGuiKey_X, false))
				m_Along = m_Along == Along::Frames ? Along::Both : Along::Frames;
			if (ImGui::IsKeyPressed(ImGuiKey_Y, false))
				m_Along = m_Along == Along::Values ? Along::Both : Along::Values;
			TypeNumber();
		}
		[[fallthrough]];
	case Act::Handle:
	{
		const bool isOver = m_IsHeld ? !ImGui::IsMouseDown(ImGuiMouseButton_Left)
									 : ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
										   ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
										   ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
		m_HasMoved |= isFar || Typed().has_value();
		if (m_HasMoved)
			ChangeKeys();
		if (isOver)
			Finish(true);
		break;
	}
	case Act::Pan:
		Pan();
		if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle))
			m_Act = Act::None;
		break;
	case Act::Playhead:
		StopAt(std::round(ToFrame(mouse.x)));
		if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
			m_Act = Act::None;
		break;
	default:
		break;
	}
}

void TimelinePanel::EndPress() // Let go where it went down: a click.
{
	m_Act = Act::None;
	if (!m_Over)
	{
		if (!m_IsMore && !m_IsLess)
			m_Chosen.Clear();
	}
	else if (m_WasChosen && m_IsMore)
	{
		for (const KeyRef& key : m_Hit)
			m_Chosen.Remove(key);
	}
	else if (m_WasChosen) // One of several that were chosen: only that one now.
	{
		m_Chosen.Clear();
		for (const KeyRef& key : m_Hit)
			m_Chosen.Add(key);
	}
}

void TimelinePanel::ChooseInBox()
{
	if (m_IsMore || m_IsLess) // Shift: also those in it. Ctrl: without them.
		m_Chosen = m_ChosenBefore;
	else
		m_Chosen.Clear();
	const ImVec2 mouse = ImGui::GetIO().MousePos, low(std::min(mouse.x, m_Pressed.x), std::min(mouse.y, m_Pressed.y)),
				 high(std::max(mouse.x, m_Pressed.x), std::max(mouse.y, m_Pressed.y));
	for (const ChannelRef& channel : m_Shown)
	{
		if (m_LockedChannels.contains(channel))
			continue;
		bool isIn = !m_IsInRows;
		for (size_t i = 0; i < m_Rows.size() && !isIn; i++)
		{
			const float y = m_RowsLow.y + float(i) * Pixels(22) - m_RowsTop;
			isIn = m_Rows[i].Joint == channel.Joint &&
				   m_Rows[i].Part.value_or(PartOf(channel.Channel)) == PartOf(channel.Channel) &&
				   y + Pixels(17) > low.y && y + Pixels(5) < high.y;
		}
		if (!isIn)
			continue;
		for (const CurveKey& key : m_Desk.Doc().CurveOf(channel))
		{
			const ImVec2 at(ToX(FrameOf(key.Seconds)), ToY(key.Value));
			if (at.x < low.x || at.x > high.x || (!m_IsInRows && (at.y < low.y || at.y > high.y)))
				continue;
			const KeyRef ref{channel.Joint, channel.Channel, key.Seconds};
			if (m_IsLess)
				m_Chosen.Remove(ref);
			else
				m_Chosen.Add(ref);
		}
	}
}

void TimelinePanel::Pan()
{
	const ImGuiIO& io = ImGui::GetIO();
	const ImVec2 mouse = io.MousePos, by(mouse.x - m_LastMouse.x, mouse.y - m_LastMouse.y);
	m_LastMouse = mouse;
	if (io.KeyCtrl) // Larger or smaller, each way for itself.
		return Zoom(std::pow(0.994f, by.x / ThemeScale()), m_IsInRows ? 1 : std::pow(0.994f, -by.y / ThemeScale()),
			ToFrame(m_Pressed.x), m_IsInRows ? 0 : ToValue(m_Pressed.y));
	const float frames = by.x / (m_Right - m_Left) * (m_To - m_From);
	const bool isAcross = std::abs(mouse.x - m_Pressed.x) >= std::abs(mouse.y - m_Pressed.y);
	if (m_IsInRows || !io.KeyShift || isAcross)
	{
		m_From -= frames;
		m_To -= frames;
	}
	if (m_IsInRows)
		m_RowsTop -= by.y;
	else if (!io.KeyShift || !isAcross)
	{
		const float values = by.y / (m_CurvesHigh.y - m_CurvesLow.y) * (m_Highest - m_Lowest);
		m_Lowest += values;
		m_Highest += values;
	}
}

// --- what is done to keys ---

bool TimelinePanel::CanEdit()
{
	if (m_Desk.CanChange())
		return true;
	m_Workspace.Say(
		!m_Workspace.IsEditing()
			? "Keys cannot be changed while the game plays"
			: std::format("{} is a part of its model's file. Make Editable makes a copy that can be changed",
				  m_Desk.NameOfClip()),
		LogLevel::Warning);
	return false;
}

// With the clip's name: the history is one for all of them.
void TimelinePanel::Commit(ClipDoc doc, const std::string& label)
{
	m_Desk.Show(std::move(doc));
	m_Desk.Commit(std::format("{} ({})", label, m_Desk.NameOfClip()));
}

void TimelinePanel::SetKeys(Insert what)
{
	if (!CanEdit())
		return;
	if (m_Joints.empty())
		return m_Workspace.Say("No joint is chosen");
	const ClipDoc& doc = m_Desk.Doc();
	ClipDoc now = doc;
	const float at = KeyFrame();
	int count = 0;
	bool isLocked = false;
	std::string parts;
	const auto moves = [&](int joint, JointPart part) { return IsLoose(joint, part) || doc.HasKeys(joint, part); };
	std::vector<std::pair<int, JointPart>> held;
	for (const int joint : m_Joints)
	{
		// A joint that stands still altogether gets a key for each of its parts.
		const bool isAny = std::ranges::any_of(s_JointParts, [&](JointPart part) { return moves(joint, part); });
		for (const JointPart part : s_JointParts)
		{
			const bool isWanted =
				what == Insert::All ? true
				: what == Insert::Moving
					? !isAny || moves(joint, part)
					: static_cast<int>(part) == static_cast<int>(what) - static_cast<int>(Insert::Position);
			if (!isWanted)
				continue;
			if (IsLocked(joint, part))
			{
				isLocked = true;
				continue;
			}
			now.SetKey(joint, part, SecondsOf(at), NumbersOf(joint, part));
			held.push_back({joint, part});
			if (joint == m_Joints.back())
				parts += (parts.empty() ? "" : ", ") + std::string(Editor::NameOf(part));
			count++;
		}
	}
	if (count == 0)
		return m_Workspace.Say(isLocked ? "Those curves are locked" : "There is nothing to set a key for");
	for (const auto& one : held) // A key holds it now.
		if (m_Loose.erase(one))
			m_LooseBefore.clear();
	Commit(std::move(now), std::format("Key {}: {} at {}", NamesOfJoints(), parts, FrameText(at)));
}

void TimelinePanel::RemoveKeysHere(std::optional<JointPart> part)
{
	if (!CanEdit())
		return;
	const ClipDoc& doc = m_Desk.Doc();
	const float at = KeyFrame();
	KeySet here;
	for (const int joint : m_Joints)
		for (int channel = 0; channel < s_ChannelCount; channel++)
			if (const ChannelRef ref{joint, channel};
				(!part || PartOf(channel) == *part) && !m_LockedChannels.contains(ref))
				if (const CurveKey* key = doc.KeyAt(ref, SecondsOf(at)))
					here.Add({joint, channel, key->Seconds});
	if (here.IsEmpty())
		return m_Workspace.Say("There is no key at this frame");
	ClipDoc now = doc;
	now.Remove(here);
	Commit(std::move(now), std::format("Delete the key of {} at {}", NamesOfJoints(), FrameText(at)));
}

void TimelinePanel::RemoveChosen()
{
	if (m_Chosen.IsEmpty() || !CanEdit())
		return;
	const std::string label = std::format(
		"Delete {}: {}", m_Chosen.Count() == 1 ? "a key" : CountText(m_Chosen.Count(), "key", "keys"), NameOfChosen());
	ClipDoc now = m_Desk.Doc();
	now.Remove(m_Chosen);
	m_Chosen.Clear();
	Commit(std::move(now), label);
}

void TimelinePanel::Copy()
{
	if (m_Chosen.IsEmpty())
		return;
	m_Copied = m_Desk.Doc().Copy(m_Chosen);
	m_Workspace.Say(std::format("Copied {}", CountText(m_Copied.size(), "key", "keys")));
}

void TimelinePanel::Paste()
{
	if (m_Copied.empty() || !CanEdit())
		return;
	std::vector<CopiedKey> keys = m_Copied;
	// Those of one joint go to the one that is chosen now.
	const bool isOneJoint =
		std::ranges::all_of(keys, [&](const CopiedKey& key) { return key.Joint == keys.front().Joint; });
	if (isOneJoint && !m_Joints.empty())
		for (CopiedKey& key : keys)
			key.Joint = NameOf(m_Joints.back());
	std::erase_if(keys,
		[&](const CopiedKey& key) { return m_LockedChannels.contains({m_Desk.Doc().Find(key.Joint), key.Channel}); });
	if (keys.empty())
		return m_Workspace.Say("Those curves are locked", LogLevel::Warning);
	ClipDoc now = m_Desk.Doc();
	const float at = KeyFrame();
	const KeySet pasted = now.Paste(keys, SecondsOf(at));
	if (pasted.IsEmpty())
		return m_Workspace.Say("This clip has none of those joints", LogLevel::Warning);
	Commit(std::move(now), std::format("Paste {} at {}", CountText(pasted.Count(), "key", "keys"), FrameText(at)));
	m_Chosen = pasted;
}

void TimelinePanel::SetWay(KeyWay way)
{
	if (m_Chosen.IsEmpty() || !CanEdit())
		return;
	ClipDoc now = m_Desk.Doc();
	now.SetWay(m_Chosen, way);
	Commit(std::move(now), std::format("{}: {}", Ui::NameOf(way), NameOfChosen()));
}

void TimelinePanel::SetHandles(HandleKind kind)
{
	if (m_Chosen.IsEmpty() || !CanEdit())
		return;
	ClipDoc now = m_Desk.Doc();
	now.SetHandles(m_Chosen, kind);
	Commit(std::move(now), std::format("{} handles: {}", Ui::NameOf(kind), NameOfChosen()));
}

// --- the keyboard ---

void TimelinePanel::UseKeys()
{
	const ImGuiIO& io = ImGui::GetIO();
	if (m_Workspace.InUse != PanelId::Timeline || m_Workspace.HasGameInput || io.WantTextInput || m_Act != Act::None ||
		ImGui::IsAnyItemActive() || ImGui::IsMouseDown(ImGuiMouseButton_Left) ||
		ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
		return;
	const auto isHit = [&](ImGuiKeyChord keys) { return ImGui::IsKeyChordPressed(keys); };
	const auto isHitOnce = [&](ImGuiKey key) { return io.KeyMods == 0 && ImGui::IsKeyPressed(key, false); };
	const bool isOverRows = ImGui::IsMouseHoveringRect(m_RowsLow, m_RowsHigh, false),
			   isOverCurves = ImGui::IsMouseHoveringRect(m_CurvesLow, m_CurvesHigh, false);
	const ImVec2 menuAt = isOverRows || isOverCurves
							  ? io.MousePos
							  : ImVec2((m_CurvesLow.x + m_CurvesHigh.x) / 2, m_CurvesLow.y + Pixels(12));
	if (isHitOnce(ImGuiKey_Space))
		m_IsPlaying ? Halt() : Start(true);
	else if (isHit(ImGuiKey_LeftArrow))
		StopAt(std::ceil(m_Frame - 0.01f) - 1);
	else if (isHit(ImGuiKey_RightArrow))
		StopAt(std::floor(m_Frame + 0.01f) + 1);
	else if (isHit(ImGuiMod_Shift | ImGuiKey_LeftArrow))
		StopAt(m_Start);
	else if (isHit(ImGuiMod_Shift | ImGuiKey_RightArrow))
		StopAt(m_End);
	else if (isHit(ImGuiKey_UpArrow))
		ToNextKey(true);
	else if (isHit(ImGuiKey_DownArrow))
		ToNextKey(false);
	else if (isHitOnce(ImGuiKey_Home))
		FrameAll();
	else if (isHitOnce(ImGuiKey_F) || isHitOnce(ImGuiKey_KeypadDecimal))
		FrameChosen();
	else if (isHitOnce(ImGuiKey_A))
		ChooseAll();
	else if (isHit(ImGuiMod_Alt | ImGuiKey_A))
		m_Chosen.Clear();
	else if (isHitOnce(ImGuiKey_I))
		SetKeys(Insert::Moving);
	else if (isHitOnce(ImGuiKey_K))
		Open(Menu::SetKey, menuAt);
	else if (isHitOnce(ImGuiKey_T) && !m_Chosen.IsEmpty())
		Open(Menu::Way, menuAt);
	else if (isHitOnce(ImGuiKey_V) && !m_Chosen.IsEmpty())
		Open(Menu::Handles, menuAt);
	else if (isHitOnce(ImGuiKey_Delete) || isHitOnce(ImGuiKey_X))
		RemoveChosen();
	else if ((isHitOnce(ImGuiKey_G) || isHitOnce(ImGuiKey_S) || isHit(ImGuiMod_Shift | ImGuiKey_D)) &&
			 !m_Chosen.IsEmpty() && CanEdit())
	{
		const bool isScale = ImGui::IsKeyPressed(ImGuiKey_S, false), isCopy = ImGui::IsKeyPressed(ImGuiKey_D, false);
		Halt();
		Begin(isScale ? Act::Scale : Act::Move, false);
		m_IsInRows = isOverRows;
		m_IsCopying = isCopy;
	}
	else if (isHit(ImGuiMod_Ctrl | ImGuiKey_C))
		Copy();
	else if (isHit(ImGuiMod_Ctrl | ImGuiKey_V))
		Paste();
}

// --- the menus ---

void TimelinePanel::Open(Menu menu, ImVec2 at)
{
	m_ToOpen = menu;
	m_MenuAt = at;
	m_NewLength = double(Length());
	m_NewRate = double(Rate());
}

void TimelinePanel::DrawSetKeyMenu()
{
	MenuHeading("Set a Key For");
	if (MenuItem("All of It", Icon::Key))
		SetKeys(Insert::All);
	if (MenuItem("What Moves Already", Icon::None, "I"))
		SetKeys(Insert::Moving);
	ImGui::Separator();
	if (MenuItem("Position", Icon::Move))
		SetKeys(Insert::Position);
	if (MenuItem("Rotation", Icon::Rotate))
		SetKeys(Insert::Rotation);
	if (MenuItem("Scale", Icon::Scale))
		SetKeys(Insert::Scale);
	ImGui::Separator();
	if (MenuItem("Delete the Keys Here", Icon::Trash))
		RemoveKeysHere({});
}

void TimelinePanel::DrawKeysMenu()
{
	const bool canChange = m_Desk.CanChange(), hasKeys = !m_Chosen.IsEmpty(), canChangeKeys = canChange && hasKeys;
	if (MenuItem("Set a Key", Icon::Key, "I", false, canChange))
		SetKeys(Insert::Moving);
	ImGui::Separator();
	if (MenuItem("Copy", Icon::Copy, "Ctrl+C", false, hasKeys))
		Copy();
	if (MenuItem("Paste", Icon::Paste, "Ctrl+V", false, canChange && !m_Copied.empty()))
		Paste();
	if (MenuItem("Duplicate", Icon::Duplicate, "Shift+D", false, canChangeKeys))
	{
		Halt();
		Begin(Act::Move, false);
		m_IsCopying = true;
		m_IsInRows = m_IsMenuInRows; // Those show no values: they stay.
	}
	if (MenuItem("Delete", Icon::Trash, "Del", false, canChangeKeys))
		RemoveChosen();
	ImGui::Separator();
	if (BeginMenu("To the Next Key", Icon::None, canChangeKeys))
	{
		DrawWays();
		EndMenu();
	}
	if (BeginMenu("Handles", Icon::None, canChangeKeys))
	{
		DrawHandles();
		EndMenu();
	}
	ImGui::Separator();
	if (MenuItem("Choose All", Icon::None, "A"))
		ChooseAll();
	if (MenuItem("Choose None", Icon::None, "Alt+A", false, hasKeys))
		m_Chosen.Clear();
	if (MenuItem("Show All", Icon::Expand, "Home"))
		FrameAll();
	if (MenuItem("Show the Chosen", Icon::Target, "F", false, hasKeys))
		FrameChosen();
}

void TimelinePanel::DrawWays()
{
	const ClipDoc& doc = m_Desk.Doc();
	const std::vector<KeyRef> keys(m_Chosen.All().begin(), m_Chosen.All().end());
	const bool areRotations =
		std::ranges::all_of(keys, [](const KeyRef& key) { return PartOf(key.Channel) == JointPart::Rotation; });
	std::optional<KeyWay> chosen;
	for (const auto& [way, name, note] : s_Ways)
	{
		const bool isOn =
			!keys.empty() && std::ranges::all_of(keys, [&](const KeyRef& key) { return doc.WayOf(key) == way; });
		if (MenuItem(name, Icon::None, nullptr, isOn, way != KeyWay::Turn || areRotations))
			chosen = way;
		Hint(note);
	}
	if (chosen)
		SetWay(*chosen);
}

void TimelinePanel::DrawHandles()
{
	const ClipDoc& doc = m_Desk.Doc();
	const std::vector<KeyRef> keys(m_Chosen.All().begin(), m_Chosen.All().end());
	std::optional<HandleKind> chosen;
	for (const auto& [kind, name, note] : s_Handles)
	{
		const bool isOn = !keys.empty() && std::ranges::all_of(keys,
											   [&](const KeyRef& ref)
											   {
												   const CurveKey* key = doc.KeyOf(ref);
												   return key && key->In == kind && key->Out == kind;
											   });
		if (MenuItem(name, Icon::None, nullptr, isOn))
			chosen = kind;
		Hint(note);
	}
	if (chosen)
		SetHandles(*chosen);
}

void TimelinePanel::DrawThinMenu()
{
	const float wide = Pixels(268), field = Pixels(112);
	MenuHeading("Fewer Keys");
	const auto row = [&](const char* text, const char* id, double& value, const NumberLook& look)
	{
		const ImVec2 at = ImGui::GetCursorScreenPos();
		TextIn(ImGui::GetWindowDrawList(), {at.x + Pixels(6), at.y}, {at.x + wide - field, at.y + FieldHeight()}, text,
			s_Colors.Text);
		ImGui::SetCursorScreenPos({at.x + wide - field, at.y});
		NumberField(id, value, look, field);
		Hint("At every half frame, each joint against the one it hangs on");
		ImGui::SetCursorScreenPos({at.x, at.y + FieldHeight() + Pixels(5)});
	};
	row("Rotations off by at most", "##thin degrees", m_ThinDegrees,
		{.Low = 0.01, .High = 30, .Step = 0.1, .HasBar = false, .Unit = "°"});
	row("Positions off by at most", "##thin positions", m_ThinCentimetres,
		{.Low = 0.001, .High = 50, .Step = 0.05, .HasBar = false, .Unit = "cm"});
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float half = std::floor(wide / 2);
	if (Button(std::format("{}###thin chosen", NamesOfJoints()).c_str(), Icon::None,
			{.IsOn = !m_ThinsAll, .IsFlat = false, .Width = half, .Corners = ImDrawFlags_RoundLeft},
			"Only the chosen joints"))
		m_ThinsAll = false;
	ImGui::SetCursorScreenPos({at.x + half, at.y});
	if (Button("Whole Clip", Icon::None,
			{.IsOn = m_ThinsAll, .IsFlat = false, .Width = wide - half, .Corners = ImDrawFlags_RoundRight},
			"Every joint of the clip"))
		m_ThinsAll = true;
	const float width = Pixels(100);
	ImGui::SetCursorScreenPos({at.x + wide - width, at.y + FieldHeight() + Pixels(8)});
	if (!Button("Reduce", Icon::None, {.IsEnabled = m_Desk.CanChange(), .IsFlat = false, .Width = width}))
		return;
	std::vector<int> joints = m_Joints;
	if (m_ThinsAll)
	{
		joints.clear();
		for (int joint = 0; static_cast<size_t>(joint) < m_Desk.Doc().Joints().size(); joint++)
			joints.push_back(joint);
	}
	std::erase_if(joints, [&](int joint)
		{ return std::ranges::any_of(s_JointParts, [&](JointPart part) { return IsLocked(joint, part); }); });
	ClipDoc now = m_Desk.Doc();
	const ClipDoc::Thinned thinned = now.Thin(joints, float(m_ThinDegrees), float(m_ThinCentimetres / 100));
	if (thinned.After == thinned.Before)
		m_Workspace.Say(std::format("It takes all {} to stay that near", CountText(thinned.Before, "key", "keys")));
	else
	{
		m_Chosen.Clear();
		Commit(std::move(now), std::format("Fewer keys: {}", m_ThinsAll ? "the whole clip" : NamesOfJoints()));
		m_Workspace.Say(std::format("{} now instead of {}, off by at most {:.2f}° and {:.2f} cm",
			CountText(thinned.After, "key", "keys"), thinned.Before, thinned.Degrees, thinned.Metres * 100));
	}
	ImGui::CloseCurrentPopup();
}

void TimelinePanel::DrawLengthMenu()
{
	const float wide = Pixels(228), field = Pixels(92);
	MenuHeading("Length");
	const auto row = [&](const char* text, const char* id, double& value, double low, double high, const char* hint)
	{
		const ImVec2 at = ImGui::GetCursorScreenPos();
		TextIn(ImGui::GetWindowDrawList(), {at.x + Pixels(6), at.y}, {at.x + wide - field, at.y + FieldHeight()}, text,
			s_Colors.Text);
		ImGui::SetCursorScreenPos({at.x + wide - field, at.y});
		const Edit edit = NumberField(id, value, {.Low = low, .High = high, .Step = 0.25, .HasBar = false}, field);
		Hint(hint);
		ImGui::SetCursorScreenPos({at.x, at.y + FieldHeight() + Pixels(5)});
		return edit.IsDone; // The file is written anew for every change, so not before that.
	};
	const bool isLength = row("Frames", "##new length", m_NewLength, 1, 100000,
				   "How many frames the clip has. Keys after its end are kept, but not played"),
			   isRate = row("Frames per Second", "##new rate", m_NewRate, 1, 240,
				   "What a frame is, here and for the numbers of keys. The keys stay at their times");
	if (isRate && !isLength) // As long as before.
		m_NewLength = double(m_Desk.Doc().Seconds()) * m_NewRate;
	if (isLength || isRate)
		m_Desk.SetLength(float(m_NewLength / m_NewRate), float(m_NewRate));
}

void TimelinePanel::DrawPopups()
{
	const Menu toOpen = std::exchange(m_ToOpen, Menu::None);
	if (toOpen != Menu::None)
		ImGui::OpenPopup(IdOfMenu(static_cast<int>(toOpen)));
	const auto show = [&](Menu menu, const auto& fill)
	{
		if (!BeginPopupMenu(IdOfMenu(static_cast<int>(menu)), m_MenuAt))
			return;
		fill();
		EndPopupMenu();
	};
	show(Menu::Clip,
		[&]
		{
			const AssetEntry* entry = m_Workspace.Edited.Assets().Find(m_MenuClip);
			if (!entry)
				return ImGui::CloseCurrentPopup();
			const bool isOwn = m_Workspace.Edited.Assets().EditableTypeOf(m_MenuClip) != nullptr,
					   isEditing = m_Workspace.IsEditing();
			if (MenuItem("Make Editable", Icon::None, nullptr, false, isEditing && !isOwn))
			{
				m_Desk.Open(m_MenuClip);
				m_Desk.MakeOwn();
			}
			Hint(isOwn ? "It is a file of the project already" : "A copy of it in the folder Animations");
			if (MenuItem("Add to the Character", Icon::Person, nullptr, false,
					isEditing && m_Desk.Object() && !m_Desk.IsPlayedByCharacter(m_MenuClip)))
				m_Desk.AddToCharacter(m_MenuClip);
			Hint("As one more motion of its Animator");
			if (MenuItem("Show in Content Browser", Icon::Browser))
				m_Workspace.ShowAsset(m_MenuClip);
		});
	if (!m_Desk.HasClip())
		return;
	show(Menu::SetKey, [&] { DrawSetKeyMenu(); });
	show(Menu::Keys, [&] { DrawKeysMenu(); });
	show(Menu::Way, [&] { DrawWays(); });
	show(Menu::Handles, [&] { DrawHandles(); });
	show(Menu::Thin, [&] { DrawThinMenu(); });
	show(Menu::Length, [&] { DrawLengthMenu(); });
}

} // namespace Engine::Editor::Ui
