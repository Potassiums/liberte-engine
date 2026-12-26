// What the mouse and the keyboard do with keys, and the menus that do the same.
#include "Editor/Animation/ClipFlip.h"
#include "Editor/Animation/KeyMagnet.h"
#include "Editor/Window/Animation/TimelinePanel.h"
#include "Editor/Window/BrowserPanel.h"
#include "Editor/Window/CanvasLook.h"
#include "Editor/Window/ItemBook.h"
#include "Engine/Core/File.h"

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
	Icon Look;
	const char* Name;
	const char* Note;
};

constexpr Choice<KeyWay> s_Ways[] = {
	{KeyWay::Constant, Icon::EaseConstant, "Constant", "It stays until the next key and jumps there"},
	{KeyWay::Linear, Icon::EaseLinear, "Linear", "Straight to the next key"},
	{KeyWay::Curve, Icon::EaseCurve, "Bézier", "Along the handles of both keys"},
	{KeyWay::Turn, Icon::Rotate, "Turn",
		"The shortest turn to the next key. X, Y and Z have their keys at the same frames"},
	{KeyWay::Sinusoidal, Icon::EaseSinusoidal, "Sinusoidal", "The weakest"},
	{KeyWay::Quadratic, Icon::EaseQuadratic, "Quadratic", ""},
	{KeyWay::Cubic, Icon::EaseCubic, "Cubic", ""},
	{KeyWay::Quartic, Icon::EaseQuartic, "Quartic", ""},
	{KeyWay::Quintic, Icon::EaseQuintic, "Quintic", ""},
	{KeyWay::Exponential, Icon::EaseExponential, "Exponential", "The strongest"},
	{KeyWay::Circular, Icon::EaseCircular, "Circular", "Slow, and then all at once"},
	{KeyWay::Back, Icon::EaseBack, "Back", "A little too far, and back"},
	{KeyWay::Bounce, Icon::EaseBounce, "Bounce", "Like a ball that is dropped"},
	{KeyWay::Elastic, Icon::EaseElastic, "Elastic", "Like a spring that is let go"},
};
constexpr Choice<KeyEase> s_Eases[] = {
	{KeyEase::Automatic, Icon::EaseAuto, "Automatic Easing", "Out for Back, Bounce and Elastic, In for the others"},
	{KeyEase::In, Icon::EaseIn, "Ease In", "Slow at this key"},
	{KeyEase::Out, Icon::EaseOut, "Ease Out", "Slow at the next key"},
	{KeyEase::InOut, Icon::EaseInOut, "Ease In and Out", "Slow at both"},
};
constexpr Choice<HandleKind> s_Handles[] = {
	{HandleKind::Free, Icon::HandlesFree, "Free", "Laid by hand, each for itself"},
	{HandleKind::Aligned, Icon::HandlesAligned, "Aligned", "Laid by hand, in one line with the other handle"},
	{HandleKind::Vector, Icon::HandlesVector, "Vector", "Points at the key beside it"},
	{HandleKind::Auto, Icon::HandlesAuto, "Automatic", "Smooth"},
	{HandleKind::AutoClamped, Icon::HandlesClamped, "Auto Clamped", "Smooth, and never beyond the keys beside it"},
	{HandleKind::Flat, Icon::HandlesFlat, "Flat", "Level"},
};

template <class Kind, size_t Count>
const Choice<Kind>& ChoiceOf(const Choice<Kind> (&all)[Count], Kind which)
{
	return *std::ranges::find(all, which, &Choice<Kind>::Which);
}

constexpr float s_LengthWidth = 228;

const char* IdOfMenu(int menu)
{
	static constexpr const char* ids[] = {"", "set a key", "keys", "way to the next key", "easing", "handles",
		"mirror keys", "snap keys", "keys snap to", "fewer keys", "clip", "length", "edit the clip", "delete the clip"};
	return ids[menu];
}

} // namespace

const char* NameOf(KeyWay way)
{
	return ChoiceOf(s_Ways, way).Name;
}
const char* NameOf(KeyEase ease)
{
	return ChoiceOf(s_Eases, ease).Name;
}
const char* NameOf(HandleKind kind)
{
	return ChoiceOf(s_Handles, kind).Name;
}
Icon IconOf(KeyWay way)
{
	return ChoiceOf(s_Ways, way).Look;
}
Icon IconOf(KeyEase ease)
{
	return ChoiceOf(s_Eases, ease).Look;
}
Icon IconOf(HandleKind kind)
{
	return ChoiceOf(s_Handles, kind).Look;
}

// --- the mouse ---

bool TimelinePanel::Snaps(bool what) const
{
	return what && m_Workspace.Settings().Timeline.Snap != ImGui::GetIO().KeyCtrl;
}

float TimelinePanel::Snapped(float frame) const
{
	return Snaps(m_Workspace.Settings().Timeline.SnapFrames) ? std::round(frame) : frame;
}

void TimelinePanel::Begin(Act act, bool isHeld)
{
	m_Act = act;
	m_IsHeld = isHeld;
	m_Along = Along::Both;
	m_IsCopying = m_HasMoved = false;
	m_Number.clear();
	m_InLine.clear();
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
		m_Chosen = MoveKeys(now, bySeconds, byValue, hasFrames, hasValues, number.has_value());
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

// By so much, and from there to what the magnet finds: another key, or a whole frame.
KeySet TimelinePanel::MoveKeys(
	ClipDoc& doc, float bySeconds, float byValue, bool hasFrames, bool hasValues, bool isTyped)
{
	const TimelineSettings& settings = m_Workspace.Settings().Timeline;
	const float reach = Pixels(7);
	const KeyMagnet magnet(m_Before, m_ChosenBefore, m_Shown, m_IsCopying);
	bool isBetweenFrames = false; // Where another key is.
	std::optional<KeyRef> held = m_IsHeld && !m_IsOverHandle ? m_Over : std::nullopt;
	if (hasFrames && !isTyped && Snaps(settings.SnapKeys))
		if (const auto pull = magnet.AlongTime(bySeconds, SecondsOf(ToFrame(reach) - ToFrame(0))))
		{
			bySeconds += pull->By;
			held = pull->Key;
			const float frame = FrameOf(pull->At.Seconds);
			isBetweenFrames = std::abs(frame - std::round(frame)) > 0.01f;
		}
	const auto timeOf = [&](float seconds)
	{
		const float to = hasFrames ? seconds + bySeconds : seconds;
		return !hasFrames || isTyped || isBetweenFrames ? to : SecondsOf(Snapped(FrameOf(to)));
	};
	std::optional<KeyMagnet::Pull> level;
	if (hasValues && !isTyped && Snaps(settings.SnapValues))
		level = magnet.AlongValues(timeOf, byValue, ToValue(0) - ToValue(reach));
	if (level)
		byValue += level->By;

	m_InLine.clear();
	const auto place = [&](const KeyRef& ref)
	{
		const CurveKey* key = m_Before.KeyOf(ref);
		return key ? vec2(timeOf(key->Seconds), key->Value + byValue) : vec2(ref.Seconds, 0);
	};
	const auto placeOfOther = [&](const KeyRef& ref) { return vec2(ref.Seconds, m_Before.KeyOf(ref)->Value); };
	if (held && !isTyped && Snaps(settings.SnapKeys))
		for (const KeyRef& other : magnet.StandingAt(place(*held).x))
			if (other.On() != held->On())
				m_InLine.push_back({place(*held), placeOfOther(other)});
	if (level)
		m_InLine.push_back({place(level->Key), placeOfOther(level->At)});
	return doc.Move(
		m_ChosenBefore,
		[&](const KeyRef&, float& seconds, float& value)
		{
			seconds = timeOf(seconds);
			value += byValue;
		},
		m_IsCopying);
}

void TimelinePanel::Finish(bool isKept)
{
	m_InLine.clear();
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

bool TimelinePanel::CanEdit(AssetId clip)
{
	const AssetEntry* entry = m_Workspace.Edited.Assets().Find(clip);
	if (!entry && (clip || !m_Desk.HasClip())) // The empty one has no file yet.
		return false;
	if (m_Workspace.IsEditing() && !m_Desk.IsLocked(clip))
		return true;
	m_Workspace.Say(m_Workspace.IsEditing() ? std::format("{} is locked", entry->Name)
											: "Clips cannot be changed while the game plays",
		LogLevel::Warning);
	return false;
}

void TimelinePanel::AnswerClick()
{
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
		CanEdit();
}

// With the clip's name: the history is one for all of them.
void TimelinePanel::Commit(ClipDoc doc, const std::string& label, const std::string& remark)
{
	m_Desk.Show(std::move(doc));
	m_Desk.Commit(std::format("{} ({})", label, m_Desk.NameOfClip()), remark);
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

// Flipped: to the joints of the other side, as in a mirror.
void TimelinePanel::Paste(bool isFlipped)
{
	if (m_Copied.empty() || !CanEdit())
		return;
	std::vector<CopiedKey> keys = isFlipped ? Flipped(m_Desk.Doc(), m_Copied) : m_Copied;
	if (keys.empty())
		return m_Workspace.Say("This clip has no joints for the other side", LogLevel::Warning);
	// Those of one joint go to the one that is chosen now.
	const bool isOneJoint =
		std::ranges::all_of(keys, [&](const CopiedKey& key) { return key.Joint == keys.front().Joint; });
	if (isOneJoint && !isFlipped && !m_Joints.empty())
		for (CopiedKey& key : keys)
			key.Joint = NameOf(m_Joints.back());
	std::erase_if(keys,
		[&](const CopiedKey& key) { return m_LockedChannels.contains({m_Desk.Doc().Find(key.Joint), key.Channel}); });
	if (keys.empty())
		return m_Workspace.Say("Those curves are locked", LogLevel::Warning);
	ClipDoc now = m_Desk.Doc();
	const float at = KeyFrame();
	const auto firstOf = [](const std::vector<CopiedKey>& all)
	{ return std::ranges::min(all, {}, [](const CopiedKey& key) { return key.Key.Seconds; }).Key.Seconds; };
	// The first of all that was copied comes to where it is pasted, also if that one is left out.
	const KeySet pasted = now.Paste(keys, SecondsOf(at) + firstOf(keys) - firstOf(m_Copied));
	if (pasted.IsEmpty())
		return m_Workspace.Say("This clip has none of those joints", LogLevel::Warning);
	Commit(std::move(now), std::format("Paste {}{} at {}", CountText(pasted.Count(), "key", "keys"),
							   isFlipped ? " flipped" : "", FrameText(at)));
	m_Chosen = pasted;
	if (!isFlipped)
		return;
	m_Joints.clear(); // Else one would not see where they went.
	for (const KeyRef& key : pasted.All())
		if (std::ranges::find(m_Joints, key.Joint) == m_Joints.end())
			ChooseJoint(key.Joint, true);
	m_Chosen = pasted;
}

void TimelinePanel::Duplicate(bool isInRows)
{
	Halt();
	Begin(Act::Move, false);
	m_IsCopying = true;
	m_IsInRows = isInRows; // Those show no values: they stay.
}

void TimelinePanel::Mirror(bool isAlongFrames, bool isAboutMiddle)
{
	if (m_Chosen.IsEmpty() || !CanEdit())
		return;
	ClipDoc now = m_Desk.Doc();
	float about = isAlongFrames ? SecondsOf(m_Frame) : 0;
	if (isAboutMiddle)
	{
		float low = std::numeric_limits<float>::max(), high = -low;
		for (const KeyRef& ref : m_Chosen.All())
		{
			const float at = isAlongFrames ? ref.Seconds : now.KeyOf(ref)->Value;
			low = std::min(low, at);
			high = std::max(high, at);
		}
		about = (low + high) / 2;
	}
	const auto mirrored = isAlongFrames ? now.Mirror(m_Chosen, about, {}) : now.Mirror(m_Chosen, {}, about);
	if (!mirrored)
		return m_Workspace.Say(
			std::format("On the other side of frame {} the clip has no room for them", FrameText(FrameOf(about))),
			LogLevel::Warning);
	const std::string label = std::format("Mirror {}: {}", isAlongFrames ? "times" : "values", NameOfChosen());
	m_Chosen = *mirrored;
	Commit(std::move(now), label);
}

void TimelinePanel::SnapChosen(const std::string& label, const std::function<float(float seconds)>& to)
{
	if (m_Chosen.IsEmpty() || !CanEdit())
		return;
	ClipDoc now = m_Desk.Doc();
	const std::string name = NameOfChosen();
	m_Chosen = now.Move(m_Chosen, [&](const KeyRef&, float& seconds, float&) { seconds = to(seconds); });
	Commit(std::move(now), std::format("{}: {}", label, name));
}

void TimelinePanel::SetWay(KeyWay way)
{
	if (m_Chosen.IsEmpty() || !CanEdit())
		return;
	ClipDoc now = m_Desk.Doc();
	now.SetWay(m_Chosen, way);
	Commit(std::move(now), std::format("{}: {}", Ui::NameOf(way), NameOfChosen()));
}

void TimelinePanel::SetEase(KeyEase ease)
{
	if (m_Chosen.IsEmpty() || !CanEdit())
		return;
	ClipDoc now = m_Desk.Doc();
	now.SetEase(m_Chosen, ease);
	Commit(std::move(now), std::format("{}: {}", Ui::NameOf(ease), NameOfChosen()));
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
	else if (isHit(ImGuiMod_Ctrl | ImGuiKey_E) && !m_Chosen.IsEmpty())
		Open(Menu::Ease, menuAt);
	else if (isHit(ImGuiMod_Ctrl | ImGuiKey_M) && !m_Chosen.IsEmpty())
		Open(Menu::Mirror, menuAt);
	else if (isHit(ImGuiMod_Shift | ImGuiKey_S) && !m_Chosen.IsEmpty())
		Open(Menu::Snap, menuAt);
	else if (isHitOnce(ImGuiKey_Delete) || isHitOnce(ImGuiKey_X))
		RemoveChosen();
	else if (isHit(ImGuiMod_Shift | ImGuiKey_D) && !m_Chosen.IsEmpty() && CanEdit())
		Duplicate(isOverRows);
	else if ((isHitOnce(ImGuiKey_G) || isHitOnce(ImGuiKey_S)) && !m_Chosen.IsEmpty() && CanEdit())
	{
		Halt();
		Begin(ImGui::IsKeyPressed(ImGuiKey_S, false) ? Act::Scale : Act::Move, false);
		m_IsInRows = isOverRows;
	}
	else if (isHit(ImGuiMod_Ctrl | ImGuiKey_C))
		Copy();
	else if (isHit(ImGuiMod_Ctrl | ImGuiKey_V))
		Paste();
	else if (isHit(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_V))
		Paste(true);
}

// --- the menus ---

void TimelinePanel::Open(Menu menu, ImVec2 at)
{
	m_ToOpen = menu;
	m_MenuAt = at;
	m_NewLength = double(Length());
	m_NewRate = double(Rate());
	m_NewName = m_Desk.NameOfClip();
	m_AsksForName = true;
}

void TimelinePanel::DrawSetKeyMenu()
{
	MenuHeading("Insert Keyframes For");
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
	// What a locked clip refuses says so.
	const bool canChange = m_Workspace.IsEditing(), hasKeys = !m_Chosen.IsEmpty(), canChangeKeys = canChange && hasKeys,
			   canPaste = canChange && !m_Copied.empty();
	const auto more = [&](const char* name, Icon icon, const char* keys, const auto& fill)
	{
		if (!BeginMenu(name, icon, canChangeKeys, keys))
			return;
		fill();
		EndMenu();
	};
	if (MenuItem("Copy", Icon::Copy, "Ctrl+C", false, hasKeys))
		Copy();
	if (MenuItem("Paste", Icon::Paste, "Ctrl+V", false, canPaste))
		Paste();
	if (MenuItem("Paste Flipped", Icon::Mirror, "Ctrl+Shift+V", false, canPaste))
		Paste(true);
	Hint("To the joints of the other side, left for right");
	ImGui::Separator();
	more("Handle Type", Icon::HandlesAligned, "V", [&] { DrawHandles(); });
	more("Interpolation Mode", Icon::EaseCurve, "T", [&] { DrawWays(); });
	more("Easing Type", Icon::EaseInOut, "Ctrl+E", [&] { DrawEases(); });
	ImGui::Separator();
	if (MenuItem("Insert Keyframes", Icon::Key, "I", false, canChange))
		SetKeys(Insert::Moving);
	Hint("At the current frame, for the chosen joints");
	if (MenuItem("Duplicate", Icon::Duplicate, "Shift+D", false, canChangeKeys) && CanEdit())
		Duplicate(m_IsMenuInRows);
	if (MenuItem("Delete Keyframes", Icon::Trash, "Del", false, canChangeKeys))
		RemoveChosen();
	ImGui::Separator();
	more("Mirror", Icon::Mirror, "Ctrl+M", [&] { DrawMirrors(); });
	more("Snap", Icon::Magnet, "Shift+S", [&] { DrawSnaps(); });
	ImGui::Separator();
	if (MenuItem("Select All", Icon::None, "A"))
		ChooseAll();
	if (MenuItem("Show All", Icon::Expand, "Home"))
		FrameAll();
	if (MenuItem("Show Selected", Icon::Target, "F", false, hasKeys))
		FrameChosen();
}

void TimelinePanel::DrawWays()
{
	const ClipDoc& doc = m_Desk.Doc();
	const std::vector<KeyRef> keys(m_Chosen.All().begin(), m_Chosen.All().end());
	const bool areRotations =
		std::ranges::all_of(keys, [](const KeyRef& key) { return PartOf(key.Channel) == JointPart::Rotation; });
	std::optional<KeyWay> chosen;
	const auto column = [&](const char* heading, KeyWay first, KeyWay last)
	{
		ImGui::BeginGroup();
		ImGui::Indent(Pixels(7)); // Above the icons.
		MenuHeading(heading);
		ImGui::Unindent(Pixels(7));
		for (const auto& [way, icon, name, note] : s_Ways)
		{
			if (way < first || way > last || (way == KeyWay::Turn && !areRotations))
				continue;
			const bool isOn =
				!keys.empty() && std::ranges::all_of(keys, [&](const KeyRef& key) { return doc.WayOf(key) == way; });
			if (ChoiceRow(name, icon, isOn, note, Pixels(132)))
				chosen = way;
		}
		ImGui::EndGroup();
	};
	column("Interpolation", KeyWay::Linear, KeyWay::Turn);
	ImGui::SameLine(0, Pixels(10));
	column("Easing (by strength)", KeyWay::Sinusoidal, KeyWay::Circular);
	ImGui::SameLine(0, Pixels(10));
	column("Dynamic Effects", KeyWay::Back, KeyWay::Elastic);
	if (!chosen)
		return;
	SetWay(*chosen);
	ImGui::CloseCurrentPopup();
}

void TimelinePanel::DrawEases()
{
	const ClipDoc& doc = m_Desk.Doc();
	const std::vector<KeyRef> keys(m_Chosen.All().begin(), m_Chosen.All().end());
	const bool areEased = std::ranges::any_of(keys, [&](const KeyRef& key) { return IsEased(doc.KeyOf(key)->Way); });
	std::optional<KeyEase> chosen;
	ImGui::BeginDisabled(!areEased);
	for (const auto& [ease, icon, name, note] : s_Eases)
	{
		const bool isOn =
			areEased && std::ranges::all_of(keys, [&](const KeyRef& key) { return doc.KeyOf(key)->Ease == ease; });
		if (ChoiceRow(name, icon, isOn, areEased ? note : "Counts from Sinusoidal to Elastic", Pixels(164)))
			chosen = ease;
	}
	ImGui::EndDisabled();
	if (!chosen)
		return;
	SetEase(*chosen);
	ImGui::CloseCurrentPopup();
}

void TimelinePanel::DrawHandles()
{
	const ClipDoc& doc = m_Desk.Doc();
	const std::vector<KeyRef> keys(m_Chosen.All().begin(), m_Chosen.All().end());
	std::optional<HandleKind> chosen;
	for (const auto& [kind, icon, name, note] : s_Handles)
	{
		const bool isOn = !keys.empty() && std::ranges::all_of(keys,
											   [&](const KeyRef& ref)
											   {
												   const CurveKey* key = doc.KeyOf(ref);
												   return key && key->In == kind && key->Out == kind;
											   });
		if (ChoiceRow(name, icon, isOn, note, Pixels(140)))
			chosen = kind;
	}
	if (!chosen)
		return;
	SetHandles(*chosen);
	ImGui::CloseCurrentPopup();
}

void TimelinePanel::DrawMirrors()
{
	if (MenuItem("By Times over Current Frame"))
		Mirror(true, false);
	if (MenuItem("By Times over Their Middle"))
		Mirror(true, true);
	if (MenuItem("By Values over Zero Value"))
		Mirror(false, false);
	if (MenuItem("By Values over Their Middle"))
		Mirror(false, true);
}

void TimelinePanel::DrawSnaps()
{
	if (MenuItem("Selection to Current Frame"))
		SnapChosen("To the current frame", [&](float) { return SecondsOf(m_Frame); });
	if (MenuItem("Selection to Nearest Frame"))
		SnapChosen("To whole frames", [&](float seconds) { return SecondsOf(std::round(FrameOf(seconds))); });
	if (MenuItem("Selection to Nearest Second"))
		SnapChosen("To whole seconds", // Of those that are in the clip.
			[last = std::floor(m_Desk.Doc().Curves().Seconds + SameKeySeconds)](float seconds)
			{ return std::min(std::round(seconds), std::max(last, std::floor(seconds))); });
	const std::vector<AnimationEvent> events = m_Desk.Doc().Curves().Events;
	if (MenuItem("Selection to Nearest Event", Icon::None, nullptr, false, !events.empty()))
		SnapChosen("To events",
			[&](float seconds)
			{
				const auto off = [&](const AnimationEvent& event) { return std::abs(event.Seconds - seconds); };
				return std::ranges::min(events, {}, off).Seconds;
			});
	ImGui::Separator();
	if (MenuItem("Flatten Handles", Icon::HandlesFlat))
		SetHandles(HandleKind::Flat);
	if (MenuItem("Current Frame to Selection") && !m_Chosen.IsEmpty())
	{
		const auto [first, last] = std::ranges::minmax(m_Chosen.All(), {}, &KeyRef::Seconds);
		StopAt(std::round(FrameOf((first.Seconds + last.Seconds) / 2)));
	}
}

void TimelinePanel::DrawSnapTo()
{
	TimelineSettings& settings = m_Workspace.Settings().Timeline;
	MenuHeading("Snap To");
	const auto row = [&](const char* name, Icon icon, bool& isOn)
	{
		if (MenuItem(name, icon, nullptr, isOn))
			isOn = !isOn;
	};
	row("Whole Frames", Icon::Grid, settings.SnapFrames);
	row("Other Keys", Icon::Key, settings.SnapKeys);
	row("Values of the Keys Beside", Icon::HandlesFlat, settings.SnapValues);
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
	if (!Button("Reduce", Icon::None, {.IsEnabled = m_Workspace.IsEditing(), .IsFlat = false, .Width = width}) ||
		!CanEdit())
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
		Commit(std::move(now), std::format("Fewer keys: {}", m_ThinsAll ? "the whole clip" : NamesOfJoints()),
			std::format("{} now instead of {}, off by at most {:.2f}° and {:.2f} cm",
				CountText(thinned.After, "key", "keys"), thinned.Before, thinned.Degrees, thinned.Metres * 100));
	}
	ImGui::CloseCurrentPopup();
}

void TimelinePanel::DrawLengthRows()
{
	const float wide = Pixels(s_LengthWidth), field = Pixels(92);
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
	ImGui::Dummy({wide, 0}); // The menu is as large as what is in it, and a place alone is nothing.
	if (isRate && !isLength) // As long as before.
		m_NewLength = double(m_Desk.Doc().Seconds()) * m_NewRate;
	if ((isLength || isRate) && CanEdit())
		m_Desk.SetLength(float(m_NewLength / m_NewRate), float(m_NewRate));
}

// What belongs to the clip as a whole. Enter after the name is all there is to say, Esc leaves it as it was.
void TimelinePanel::DrawEditMenu()
{
	if (std::exchange(m_AsksForName, false))
		ImGui::SetKeyboardFocusHere();
	const bool isDone = TextField("##name of clip", m_NewName, Pixels(s_LengthWidth)).IsDone,
			   isLeft = ImGui::IsItemDeactivated();
	const auto isHit = [](ImGuiKey key) { return ImGui::IsKeyPressed(key, false); };
	const ImVec2 at = ImGui::GetCursorScreenPos();
	ImGui::SetCursorScreenPos({at.x, at.y + Pixels(5)});
	if (isDone)
	{
		m_AsksForName = !CanEdit() || !m_Desk.Rename(m_NewName); // For another one, then.
		if (!m_AsksForName)
			m_NewName = m_Desk.NameOfClip();
	}
	if (isLeft && !m_AsksForName && (isHit(ImGuiKey_Enter) || isHit(ImGuiKey_KeypadEnter) || isHit(ImGuiKey_Escape)))
		ImGui::CloseCurrentPopup();
	DrawLengthRows();
}

std::string TimelinePanel::WhyItStays(AssetId clip) const
{
	const AssetEntry* entry = m_Workspace.Edited.Assets().Find(clip);
	if (!entry || !m_Desk.IsPart(clip))
		return "";
	return entry->Provider.empty() ? "It is part of " + PathToUtf8(PathFromUtf8(entry->Path).filename())
								   : "It comes from " + entry->Provider;
}

void TimelinePanel::AskToDelete(AssetId clip)
{
	if (!CanEdit(clip))
		return;
	m_MenuClip = clip;
	Open(Menu::Delete, {});
}

void TimelinePanel::DrawClipMenu()
{
	const AssetId clip = m_MenuClip;
	if (!m_Workspace.Edited.Assets().Find(clip))
		return ImGui::CloseCurrentPopup();
	const bool isEditing = m_Workspace.IsEditing(), isLocked = m_Desk.IsLocked(clip);
	const std::string stays = WhyItStays(clip);
	if (MenuItem(isLocked ? "Unlock" : "Lock", isLocked ? Icon::LockOpen : Icon::Lock, nullptr, false, isEditing))
		m_Desk.SetLocked(clip, !isLocked);
	if (MenuItem("Duplicate", Icon::Duplicate, nullptr, false, isEditing))
		m_Desk.Duplicate(clip);
	if (MenuItem("Rename", Icon::Rename, nullptr, false, isEditing) && CanEdit(clip))
	{
		m_Desk.Open(clip);
		if (m_Desk.HasClip())
			Open(Menu::Edit, m_MenuAt);
	}
	if (MenuItem("Delete", Icon::Trash, nullptr, false, isEditing && stays.empty()))
		AskToDelete(clip);
	Hint(stays);
	ImGui::Separator();
	if (MenuItem("Add to the Character", Icon::Person, nullptr, false,
			isEditing && m_Desk.Object() && !m_Desk.IsMotionOfCharacter(clip)))
		m_Desk.AddToCharacter(clip);
	Hint("As one more motion of its Animator");
	if (MenuItem("Show in Content Browser", Icon::Browser))
		m_Workspace.ShowAsset(clip);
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
	show(Menu::Clip, [&] { DrawClipMenu(); });
	if (const char* id = IdOfMenu(static_cast<int>(Menu::Delete)); ImGui::IsPopupOpen(id))
	{
		const AssetEntry* entry = m_Workspace.Edited.Assets().Find(m_MenuClip);
		const std::vector<std::string> paths(entry ? 1 : 0, entry ? entry->Path : "");
		DrawDeleteFiles(m_Workspace, id, paths,
			m_Desk.IsPlayedByCharacter(m_MenuClip) ? m_Desk.NameOfCharacter() + " plays it." : "");
	}
	if (!m_Desk.HasClip())
		return;
	show(Menu::SetKey, [&] { DrawSetKeyMenu(); });
	show(Menu::Keys, [&] { DrawKeysMenu(); });
	show(Menu::Way, [&] { DrawWays(); });
	show(Menu::Ease, [&] { DrawEases(); });
	show(Menu::Handles, [&] { DrawHandles(); });
	show(Menu::Mirror, [&] { DrawMirrors(); });
	show(Menu::Snap, [&] { DrawSnaps(); });
	show(Menu::SnapTo, [&] { DrawSnapTo(); });
	show(Menu::Thin, [&] { DrawThinMenu(); });
	show(Menu::Length,
		[&]
		{
			MenuHeading("Length");
			DrawLengthRows();
		});
	show(Menu::Edit, [&] { DrawEditMenu(); });
}

} // namespace Engine::Editor::Ui
