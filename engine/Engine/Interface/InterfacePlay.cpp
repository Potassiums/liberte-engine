#include "Engine/Interface/InterfacePlay.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>

namespace Engine
{

namespace
{

constexpr double FirstWait = 0.4, NextWait = 0.12; // Seconds until an arrow that is held goes on, and again.
constexpr float Tilted = 0.6f, Upright = 0.4f;     // From where on a stick counts, and up to where it does not again.

bool PressesButtons(InputControl control)
{
	return control == InputControl::Enter || control == InputControl::KeypadEnter || control == InputControl::Space ||
		   control == InputControl::GamepadSouth;
}

} // namespace

InterfacePlay::InterfacePlay(World& world, AssetView& assets, double secondsPerStep)
	: m_World(world),
	  m_Texts(assets.Kept<TextBook>()),
	  m_SecondsPerStep(secondsPerStep)
{
}

void InterfacePlay::SetPixels(vec2 pixels)
{
	pixels = glm::max(pixels, vec2(1));
	if (pixels == m_Pixels)
		return;
	m_Pixels = pixels;
	m_IsOld = true;
}

const InterfaceLayout& InterfacePlay::Layout() const
{
	if (m_IsOld || m_Revision != m_World.Revision())
	{
		m_Layout = LayOutFor(m_Pixels);
		m_IsOld = false;
		m_Revision = m_World.Revision();
	}
	return m_Layout;
}

InterfaceLayout InterfacePlay::LayOutFor(vec2 pixels) const
{
	return LayOut(m_World, m_Texts, pixels, {.Looks = &m_Looks});
}

// --- what can be pressed ---

int InterfacePlay::MenuNow() const
{
	const InterfaceLayout& layout = Layout();
	for (size_t i = layout.Canvases.size(); i-- > 0;)
		if (layout.Canvases[i].Component && layout.Canvases[i].Component->IsMenu)
			return static_cast<int>(i);
	return -1;
}

bool InterfacePlay::CanPress(const BoxPlace& box) const
{
	return box.IsShown && box.Pressable && box.Pressable->IsEnabled && static_cast<int>(box.Canvas) >= MenuNow();
}

const BoxPlace* InterfacePlay::First(uint32_t canvas) const
{
	const BoxPlace* first = nullptr;
	for (const BoxPlace& box : Layout().Boxes)
		if (box.Canvas == canvas && CanPress(box) && (!first || (box.Pressable->IsFirst && !first->Pressable->IsFirst)))
			first = &box;
	return first;
}

bool InterfacePlay::Choose(Entity button)
{
	if (button != Entity::None)
	{
		m_IsOld = true; // A script may have shown it just now.
		const BoxPlace* box = Layout().Find(button);
		if (!box || !CanPress(*box))
			return false;
	}
	m_Chosen = button;
	m_UsesKeys = button != Entity::None;
	return true;
}

Result<void> InterfacePlay::Click(Entity button)
{
	const auto name = [&] { return std::format("'{}'", m_World.NameOf(button)); };
	if (!m_World.IsAlive(button))
		return Error{"there is no such entity any more"};
	if (!m_World.Has<Button>(button))
		return Error{name() + " has no Button"};
	m_IsOld = true; // Something may have been changed since the last step.
	const BoxPlace* box = Layout().Find(button);
	if (!box)
		return Error{name() + " cannot be seen: it has no Box, or its Canvas is not shown"};
	if (!box->IsShown)
		return Error{name() + " cannot be seen: its Box, or one around it, is not shown"};
	if (!box->Pressable->IsEnabled)
		return Error{name() + " is not enabled"};
	if (const int menu = MenuNow(); static_cast<int>(box->Canvas) < menu)
		return Error{std::format("{} cannot be clicked while the menu '{}' is shown", name(),
			m_World.NameOf(Layout().Canvases[static_cast<size_t>(menu)].Source))};
	m_Clicked.push_back(button);
	return {};
}

bool InterfacePlay::WasClicked(Entity button) const
{
	return std::ranges::find(m_Clicks, button) != m_Clicks.end();
}

// --- the mouse ---

void InterfacePlay::FindPointer(vec2 pointer)
{
	const int menu = MenuNow();
	const BoxPlace* over = Layout().At(pointer, [&](const BoxPlace& box)
		{ return static_cast<int>(box.Canvas) >= menu && (box.Pressable || box.Component->BlocksPointer); });
	m_IsPointerOver = over || menu >= 0;
	const Entity button = over && CanPress(*over) ? over->Source : Entity::None;
	// In a menu keys have the last word until the mouse is moved.
	if (!m_UsesKeys || menu < 0)
		m_Chosen = m_Held == Entity::None || m_Held == button ? button : Entity::None;
}

bool InterfacePlay::Push(const InputEvent& event)
{
	const bool isMouse = event.Control == InputControl::Count || IsMotion(event.Control) ||
						 (event.Control >= InputControl::MouseLeft && event.Control <= InputControl::MouseForward);
	const bool isEmpty = !m_World.HasAny<Box>();
	if (!isMouse)
	{
		m_UsesKeys |= std::abs(event.Value) > Tilted;
		return PushKey(event);
	}
	if (event.Control == InputControl::Count)
	{
		if (m_HasPointer && event.Pointer != m_Pointer)
			m_UsesKeys = false;
		m_HasPointer = true;
		m_Pointer = event.Pointer;
		if (!isEmpty)
			FindPointer(m_Pointer);
		return false; // Where the mouse is may always be asked.
	}
	if (isEmpty && m_Taken.empty())
		return false;
	if (IsMotion(event.Control))
		return event.Control == InputControl::WheelX || event.Control == InputControl::WheelY ? m_IsPointerOver
																							  : MenuNow() >= 0;
	if (event.Value != 0)
	{
		m_UsesKeys = false;
		if (m_HasPointer)
			FindPointer(m_Pointer);
		if (!m_IsPointerOver)
			return false;
		m_Taken.push_back(event.Control);
		if (event.Control == InputControl::MouseLeft && m_Chosen != Entity::None)
		{
			m_HeldBy = event.Control;
			m_Held = m_Chosen;
		}
		return true;
	}
	if (event.Control == m_HeldBy)
	{
		FindPointer(m_Pointer);
		LetGo(m_Chosen == m_Held);
		FindPointer(m_Pointer);
	}
	return std::erase(m_Taken, event.Control) > 0;
}

void InterfacePlay::LetGo(bool isClick)
{
	if (isClick && m_Held != Entity::None)
		m_Clicked.push_back(m_Held);
	m_Held = Entity::None;
	m_HeldBy = InputControl::Count;
}

// --- keys and gamepads ---

bool InterfacePlay::PushKey(const InputEvent& event)
{
	const InputControl control = event.Control;
	const bool isDown = event.Value != 0;
	if (control == InputControl::LeftShift || control == InputControl::RightShift)
		m_IsShiftHeld = isDown;
	const bool isStick = control == InputControl::GamepadLeftX || control == InputControl::GamepadLeftY;
	if (IsButton(control) && !isDown)
	{
		if (control == m_GoingBy)
			m_Going = Way::None;
		if (control == m_HeldBy)
			LetGo(true);
		return std::erase(m_Taken, control) > 0;
	}
	const int axis = control == InputControl::GamepadLeftX ? 0 : 1;
	if (isStick)
		m_Stick[axis] = event.Value;
	const int menu = MenuNow();
	if (menu < 0)
	{
		if (isStick)
			m_StickOfGame[axis] = event.Value;
		return false;
	}

	const auto go = [&](Way way)
	{
		Go(way);
		m_Going = way;
		m_GoingBy = control;
		m_GoesAgain = FirstWait;
	};
	if (isStick)
	{
		const vec2 tilt = glm::abs(m_Stick);
		const bool isGoing = m_Going != Way::None && !IsButton(m_GoingBy);
		if (std::max(tilt.x, tilt.y) < Upright)
		{
			if (isGoing)
				m_Going = Way::None;
		}
		else if (std::max(tilt.x, tilt.y) > Tilted)
		{
			const Way way =
				tilt.x > tilt.y ? (m_Stick.x > 0 ? Way::Right : Way::Left) : (m_Stick.y > 0 ? Way::Up : Way::Down);
			if (!isGoing || m_Going != way)
				go(way);
		}
		// That it goes back to the middle is told to the game as well. Or whoever walked when the menu was opened would
		// walk on when it is closed.
		float& known = m_StickOfGame[axis];
		if (event.Value * known < 0 || std::abs(event.Value) >= std::abs(known))
			return true;
		known = event.Value;
		return false;
	}
	Way way = Way::None;
	switch (control)
	{
	case InputControl::Left:
	case InputControl::GamepadLeft:
		way = Way::Left;
		break;
	case InputControl::Right:
	case InputControl::GamepadRight:
		way = Way::Right;
		break;
	case InputControl::Up:
	case InputControl::GamepadUp:
		way = Way::Up;
		break;
	case InputControl::Down:
	case InputControl::GamepadDown:
		way = Way::Down;
		break;
	case InputControl::Tab:
		way = m_IsShiftHeld ? Way::Previous : Way::Next;
		break;
	default:
		break;
	}
	if (way != Way::None)
		go(way);
	else if (!PressesButtons(control))
		return false;
	else if (m_Held == Entity::None)
	{
		const BoxPlace* chosen = m_Chosen == Entity::None ? nullptr : Layout().Find(m_Chosen);
		if (chosen && CanPress(*chosen))
		{
			m_HeldBy = control;
			m_Held = m_Chosen;
		}
		else
			Go(Way::Next);
	}
	m_Taken.push_back(control);
	return true;
}

// To the nearest one that way. What lies beside the way there counts double, so that a column is gone through before
// the next one is begun.
void InterfacePlay::Go(Way way)
{
	m_UsesKeys = true;
	const int menu = MenuNow();
	if (menu < 0 || way == Way::None)
		return;
	const InterfaceLayout& layout = Layout();
	const BoxPlace* chosen = m_Chosen == Entity::None ? nullptr : layout.Find(m_Chosen);
	if (!chosen || !CanPress(*chosen))
	{
		const BoxPlace* first = First(static_cast<uint32_t>(menu));
		m_Chosen = first ? first->Source : Entity::None;
		return;
	}
	std::vector<const BoxPlace*> all;
	for (const BoxPlace& box : layout.Boxes)
		if (CanPress(box))
			all.push_back(&box);
	if (way == Way::Next || way == Way::Previous)
	{
		const size_t at = static_cast<size_t>(std::ranges::find(all, chosen) - all.begin());
		m_Chosen = all[(at + (way == Way::Next ? 1 : all.size() - 1)) % all.size()]->Source;
		return;
	}
	struct Rect
	{
		vec2 Low, High;
	};
	const auto rectOf = [](const BoxPlace& box)
	{
		Rect rect{vec2(std::numeric_limits<float>::max()), vec2(-std::numeric_limits<float>::max())};
		for (const vec2 corner : {vec2(0), vec2(box.Size.x, 0), vec2(0, box.Size.y), box.Size})
		{
			rect.Low = glm::min(rect.Low, box.Place(corner));
			rect.High = glm::max(rect.High, box.Place(corner));
		}
		return rect;
	};
	const Rect from = rectOf(*chosen);
	const int axis = way == Way::Left || way == Way::Right ? 0 : 1;
	const float sign = way == Way::Right || way == Way::Down ? 1.0f : -1.0f;
	const float half = (from.High[axis] - from.Low[axis]) / 2; // What begins beside it lies not that way.
	const auto nearest = [&](bool isAround) // The next one, or if there is none, the first at the other end.
	{
		const BoxPlace* best = nullptr;
		float least = std::numeric_limits<float>::max();
		for (const BoxPlace* box : all)
		{
			if (box == chosen)
				continue;
			const Rect to = rectOf(*box);
			const float ahead = ((to.Low + to.High)[axis] - (from.Low + from.High)[axis]) / 2 * sign;
			if (isAround ? ahead >= -half : ahead <= half)
				continue;
			// How far they are apart to the side: nothing while one is beside the other.
			const float beside =
				std::max({0.0f, to.Low[1 - axis] - from.High[1 - axis], from.Low[1 - axis] - to.High[1 - axis]});
			const float between = std::abs((to.Low + to.High)[1 - axis] - (from.Low + from.High)[1 - axis]) / 2;
			const float distance = ahead + beside * (isAround ? 1000.0f : 4.0f) + between * 0.1f;
			if (distance < least)
			{
				least = distance;
				best = box;
			}
		}
		return best;
	};
	const BoxPlace* next = nearest(false);
	if (!next)
	{
		next = nearest(true);
		// Only straight back along the same row or column.
		if (next)
			if (const Rect to = rectOf(*next);
				to.Low[1 - axis] > from.High[1 - axis] || to.High[1 - axis] < from.Low[1 - axis])
				next = nullptr;
	}
	if (next)
		m_Chosen = next->Source;
}

// --- a step ---

void InterfacePlay::Forget()
{
	const auto isGone = [&](Entity button)
	{
		const BoxPlace* box = m_World.IsAlive(button) ? Layout().Find(button) : nullptr;
		return !box || !CanPress(*box);
	};
	if (m_Held != Entity::None && isGone(m_Held))
		LetGo(false);
	if (m_Chosen != Entity::None && isGone(m_Chosen))
		m_Chosen = Entity::None;
}

void InterfacePlay::Fade()
{
	std::unordered_map<Entity, ButtonLook> looks;
	m_World.Each<Button>(
		[&](Entity entity, const Button& button)
		{
			const auto found = m_Looks.find(entity);
			const ButtonLook aim{entity == m_Chosen || entity == m_Held ? 1.0f : 0.0f,
				entity == m_Held && (m_Chosen == m_Held || m_UsesKeys) ? 1.0f : 0.0f, button.IsEnabled ? 0.0f : 1.0f};
			if (found == m_Looks.end() || button.FadeSeconds <= 0) // A new one does not fade into what it is.
			{
				looks[entity] = aim;
				return;
			}
			const float most = float(m_SecondsPerStep) / button.FadeSeconds;
			const auto near = [&](float now, float to) { return now + std::clamp(to - now, -most, most); };
			const ButtonLook& now = found->second;
			looks[entity] = {
				near(now.Chosen, aim.Chosen), near(now.Pressed, aim.Pressed), near(now.Disabled, aim.Disabled)};
		});
	m_Looks = std::move(looks);
}

void InterfacePlay::Step()
{
	m_Clicks = std::exchange(m_Clicked, {});
	m_IsOld = true;
	if (!m_World.HasAny<Box>())
	{
		m_Chosen = m_Held = m_LastMenu = Entity::None;
		m_Going = Way::None;
		m_IsPointerOver = false;
		m_Looks.clear();
		return;
	}
	Forget();
	const int menu = MenuNow();
	const Entity menuNow = menu < 0 ? Entity::None : Layout().Canvases[static_cast<size_t>(menu)].Source;
	if (menuNow != m_LastMenu)
	{
		m_LastMenu = menuNow;
		m_Going = Way::None;
		if (m_UsesKeys)
			m_Chosen = Entity::None;
	}
	// Whoever plays with keys finds something chosen in a menu that opens.
	if (menu >= 0 && m_Chosen == Entity::None && m_UsesKeys)
		if (const BoxPlace* first = First(static_cast<uint32_t>(menu)))
			m_Chosen = first->Source;
	if (m_Going != Way::None && menu >= 0)
	{
		m_GoesAgain -= m_SecondsPerStep;
		if (m_GoesAgain <= 0)
		{
			Go(m_Going);
			m_GoesAgain += NextWait;
		}
	}
	if (m_HasPointer) // What is under it may have moved.
		FindPointer(m_Pointer);
	Fade();
	m_IsOld = true;
}

} // namespace Engine
