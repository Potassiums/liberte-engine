#pragma once
// The interface of a game that is played: what the mouse is over, which button is chosen, held down or was clicked, and
// which Canvases that opened.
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
	bool IsMenuOpen() const { return MenuNow() >= 0; }     // The mouse is for that, and has to be seen.
	bool Choose(Entity button);                            // None: none. False: that is no button that can be seen.
	// As if somebody had clicked it. An error if nobody could.
	Result<void> Click(Entity button);
	// A link has opened a menu (CanvasLink), or a Pause Menu is open. Esc, or the right button of a gamepad, closes the
	// last one.
	bool CanGoBack() const;
	bool TakesEscape() const { return CanGoBack() || CanPause(); } // It would close a menu or open the Pause Menu.
	// A Pause Menu is open, or in its place a menu that it has opened: the game stands still. As of the last step.
	bool IsPaused() const { return m_IsPaused; }
	bool IsOnMenu(Entity entity) const; // On one that is shown. Its scripts go on while the game stands still.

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

	struct Opened // By a link or, if it is a Pause Menu, by whatever else, and not closed yet.
	{
		Entity From = Entity::None; // None: from the game itself.
		Entity To = Entity::None;
		Entity By = Entity::None;
		bool HidesFrom = false;
		int Layer = 0; // It had before.
	};

	bool CanPress(const BoxPlace& box) const;
	int MenuNow() const; // The Canvas on top that is a menu, by its place in the layout. -1: there is none.
	void FindPointer(vec2 pointer);
	void Go(Way way);
	bool PushKey(const InputEvent& event);
	void LetGo(bool isClick);
	void Forget(); // What is gone or cannot be pressed any more.
	void Fade();
	const BoxPlace* First(uint32_t canvas) const;
	Canvas* CanvasOf(Entity entity) const; // Null: it has none, or is gone.
	void FollowLink(Entity button);
	void GoBack();
	void ForgetClosed(); // What somebody else has hidden is not open any more.
	void PutAbove(Entity canvas, Entity other);
	bool IsPauseMenu(Entity entity) const;
	bool HasPaused() const; // One is open, also if a menu that it has opened is shown in its place.
	bool CanPause() const;  // There is one, and no menu is open.
	void Pause();
	void FindPause(); // One that somebody else has shown is open as well.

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
	std::vector<Opened> m_Opened; // The last one at the end.
	bool m_WantsBack = false;
	bool m_WantsPause = false;
	bool m_IsPaused = false;
	Entity m_Returned = Entity::None;  // What had opened the Canvas that was closed just now.
	std::vector<InputControl> m_Taken; // Keys that went down for the interface: that they come up is for it as well.
};

} // namespace Engine
