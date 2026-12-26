#pragma once
// The interface of a game that is played: what the mouse is over, which button is chosen, held down or was clicked.
//
// It sees every event before the game's actions do and keeps those that are for it. Which button the mouse is over is
// decided by where they lay in the last step, because that is what the player saw.
#include "Engine/Input/InputEvent.h"
#include "Engine/Interface/InterfaceLayout.h"

namespace Engine
{

class InterfacePlay
{
public:
	static constexpr vec2 UsualPixels = vec2(1280, 720);

	// The world and the assets have to be there for as long as this is.
	InterfacePlay(World& world, AssetView& assets, double secondsPerStep);

	// How large the picture is that the player sees. Whoever shows it says so.
	void SetPixels(vec2 pixels);
	vec2 Pixels() const { return m_Pixels; }

	// True: it was for the interface, and is not for the game.
	bool Push(const InputEvent& event);
	// What was clicked since the last step is what Clicks says from now on.
	void Step();

	// In the order in which that happened. They may be gone by now.
	std::span<const Entity> Clicks() const { return m_Clicks; }
	bool WasClicked(Entity button) const;
	Entity Chosen() const { return m_Chosen; }             // None: no button is.
	Entity Held() const { return m_Held; }                 // Pressed and not let go yet.
	bool IsPointerOver() const { return m_IsPointerOver; } // Something that keeps the mouse from the game.
	bool Choose(Entity button);                            // None: none. False: that is no button that can be seen.
	// As if somebody had clicked it. An error if nobody could.
	Result<void> Click(Entity button);

	// Where everything lies now, or would on a picture of another size.
	const InterfaceLayout& Layout() const;
	InterfaceLayout LayOutFor(vec2 pixels) const;

private:
	enum class Way : uint8_t
	{
		None,
		Left,
		Right,
		Up,
		Down,
		Next,
		Previous,
	};

	bool CanPress(const BoxPlace& box) const;
	int MenuNow() const; // The Screen on top that is a menu, by its place in the layout. -1: there is none.
	void FindPointer(vec2 pointer);
	void Go(Way way);
	bool PushKey(const InputEvent& event);
	void LetGo(bool isClick);
	void Forget(); // What is gone or cannot be pressed any more.
	void Fade();
	const BoxPlace* First(uint32_t screen) const;

	World& m_World;
	TextBook& m_Texts;
	double m_SecondsPerStep;
	vec2 m_Pixels = UsualPixels;
	vec2 m_Pointer{-1.0f};
	mutable InterfaceLayout m_Layout;
	mutable bool m_IsOld = true;
	mutable uint64_t m_Revision = 0; // Of the world, when it was laid out: the layout points at components.

	Entity m_Chosen = Entity::None;
	Entity m_Held = Entity::None;
	InputControl m_HeldBy = InputControl::Count;
	bool m_IsPointerOver = false;
	bool m_UsesKeys = false; // They, or a gamepad, were used later than the mouse.
	bool m_HasPointer = false;
	Entity m_LastMenu = Entity::None;
	Way m_Going = Way::None; // An arrow or the stick is held.
	InputControl m_GoingBy = InputControl::Count;
	double m_GoesAgain = 0; // Seconds until it goes on.
	vec2 m_Stick{0.0f};
	vec2 m_StickOfGame{0.0f}; // As the game knows it, which hears of it only while there is no menu.
	bool m_IsShiftHeld = false;
	std::unordered_map<Entity, ButtonLook> m_Looks;
	std::vector<Entity> m_Clicked, m_Clicks;
	std::vector<InputControl> m_Taken; // Keys that went down for the interface: that they come up is for it as well.
};

} // namespace Engine
