#pragma once
// Named actions: a game asks for "Jump" and "Move", and the project's input map says which keys, buttons and sticks
// mean that.
#include "Engine/Input/InputEvent.h"

#include <array>
#include <map>
#include <string>
#include <vector>

namespace Engine
{

enum class ActionKind : uint8_t
{
	Button, // Down or not.
	Axis,   // A number, from -1 to 1 unless a motion is bound to it.
	Vector, // Two numbers, together no longer than 1 unless a motion is bound to it.
};
void Describe(EnumBuilder<ActionKind>& type);

enum class ActionPart : uint8_t
{
	X,
	Y,
};
void Describe(EnumBuilder<ActionPart>& type);

enum class AxisDirection : uint8_t
{
	Both,
	Positive,
	Negative
};
enum class AssignmentMode : uint8_t
{
	Automatic,
	Manual,
	Join
};
enum class BindingConflict : uint8_t
{
	Ask,
	Allow,
	Reject,
	Swap,
	Replace
};
enum class InputCategory : uint8_t
{
	KeyboardKey,
	KeyboardModifier,
	MouseButton,
	MouseWheel,
	MouseMovement,
	GamepadFace,
	GamepadDPad,
	GamepadBumper,
	GamepadTrigger,
	GamepadStickButton,
	GamepadStickAxis,
	GamepadSystem
};
void Describe(EnumBuilder<AxisDirection>& type);
void Describe(EnumBuilder<AssignmentMode>& type);
void Describe(EnumBuilder<BindingConflict>& type);
void Describe(EnumBuilder<InputCategory>& type);
InputCategory CategoryOf(InputControl control);

struct BindingRules
{
	bool CanRebind = true, CanClear = true;
	BindingConflict Conflict = BindingConflict::Ask;
	std::vector<InputCategory> AllowedCategories, BlockedCategories;
	std::vector<InputControl> AllowedControls, BlockedControls;
	std::string Context; // Actions used at different times need not conflict.
};
void Describe(StructBuilder<BindingRules>& type);

struct InputBinding
{
	InputControl Control = InputControl::Space;
	float Scale = 1;                 // -1 turns it around.
	ActionPart Part = ActionPart::X; // Of a vector: which of the two it is added to.
	AxisDirection Direction = AxisDirection::Both;
	int Player = 0; // 0: a default for everyone.
	std::string Id; // Stable within an action, also when the defaults are rearranged.
	bool Disabled = false;
};
void Describe(StructBuilder<InputBinding>& type);

struct InputAction
{
	std::string Name;
	ActionKind Kind = ActionKind::Button;
	float DeadZone = 0.15f; // Sticks never rest exactly at 0.
	std::vector<InputBinding> Bindings;
	BindingRules Rules;
};
void Describe(StructBuilder<InputAction>& type);

struct InputMap
{
	std::vector<InputAction> Actions;
	int Players = 1;
	AssignmentMode Assignment = AssignmentMode::Automatic;
	bool SharedKeyboard = true;
	InputControl JoinButton = InputControl::GamepadStart;
};
void Describe(StructBuilder<InputMap>& type);

struct ActionState
{
	vec2 Value{0.0f};    // A button and an axis have only the x.
	bool IsDown = false; // Its value is at least half.
	// Since the last step. Both are true for a tap that began and ended in between; IsDown is false then.
	bool WasPressed = false;
	bool WasReleased = false;
};

// To look only.
class InputView
{
public:
	virtual ~InputView() = default;
	// Null when the map has no such action.
	virtual const ActionState* Find(std::string_view action) const = 0;
	virtual float ValueOf(InputControl control) const = 0;
	virtual vec2 Pointer() const = 0;
	virtual const InputView* ForPlayer(int player) const { return player == 1 ? this : nullptr; }
};

// Turns events into the state of the actions, step by step. The game's fixed steps and the frames on the screen don't
// come in time with each other, so each has a reader of its own and gets every event: a key pressed between two fixed
// steps is seen by exactly one of them.
class InputReader final : public InputView
{
public:
	// What is held stays held.
	void SetMap(InputMap map);
	void Push(const InputEvent& event);
	// What came in since the last call becomes what the functions below say.
	void Step();

	const ActionState* Find(std::string_view action) const override;
	const InputMap& Map() const { return m_Map; }
	float ValueOf(InputControl control) const override { return m_Shown[static_cast<size_t>(control)]; }
	vec2 Pointer() const override { return m_Pointer; }

private:
	using Values = std::array<float, s_InputControlCount>;
	static vec2 Evaluate(const InputAction& action, const Values& values);
	void Update(size_t action);

	InputMap m_Map;
	Values m_Now{};   // With every event so far.
	Values m_Shown{}; // As of the last step.
	vec2 m_Pointer{0.0f};
	std::vector<ActionState> m_Next;   // Being put together, for each action of the map.
	std::vector<ActionState> m_States; // As of the last step.
	std::array<std::vector<uint32_t>, s_InputControlCount> m_ActionsOf; // Those a control is bound to.
};

} // namespace Engine
