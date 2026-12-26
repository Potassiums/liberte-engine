#include "Engine/Input/InputMap.h"

#include <algorithm>
#include <format>
#include <set>

namespace Engine
{

void Describe(EnumBuilder<AxisDirection>& type)
{
	type.Name("AxisDirection")
		.Value("Both", AxisDirection::Both)
		.Value("Positive", AxisDirection::Positive)
		.Value("Negative", AxisDirection::Negative);
}

void Describe(EnumBuilder<AssignmentMode>& type)
{
	type.Name("AssignmentMode")
		.Value("Automatic", AssignmentMode::Automatic)
		.Value("Manual", AssignmentMode::Manual)
		.Value("Join", AssignmentMode::Join);
}

void Describe(EnumBuilder<BindingConflict>& type)
{
	type.Name("BindingConflict")
		.Value("Ask", BindingConflict::Ask)
		.Value("Allow", BindingConflict::Allow)
		.Value("Reject", BindingConflict::Reject)
		.Value("Swap", BindingConflict::Swap)
		.Value("Replace", BindingConflict::Replace);
}

void Describe(EnumBuilder<InputCategory>& type)
{
	type.Name("InputCategory");
#define CATEGORY(name) type.Value(#name, InputCategory::name)
	CATEGORY(KeyboardKey);
	CATEGORY(KeyboardModifier);
	CATEGORY(MouseButton);
	CATEGORY(MouseWheel);
	CATEGORY(MouseMovement);
	CATEGORY(GamepadFace);
	CATEGORY(GamepadDPad);
	CATEGORY(GamepadBumper);
	CATEGORY(GamepadTrigger);
	CATEGORY(GamepadStickButton);
	CATEGORY(GamepadStickAxis);
	CATEGORY(GamepadSystem);
#undef CATEGORY
}

InputCategory CategoryOf(InputControl control)
{
	using enum InputControl;
	if (control < LeftShift || (control > RightSuper && control < MouseLeft))
		return InputCategory::KeyboardKey;
	if (control < MouseLeft)
		return InputCategory::KeyboardModifier;
	if (control < GamepadSouth)
		return InputCategory::MouseButton;
	if (control < GamepadLeftBumper)
		return InputCategory::GamepadFace;
	if (control < GamepadBack)
		return InputCategory::GamepadBumper;
	if (control < GamepadLeftStick)
		return InputCategory::GamepadSystem;
	if (control < GamepadUp)
		return InputCategory::GamepadStickButton;
	if (control < GamepadLeftX)
		return InputCategory::GamepadDPad;
	if (control < GamepadLeftTrigger)
		return InputCategory::GamepadStickAxis;
	if (control < MouseX)
		return InputCategory::GamepadTrigger;
	return control < WheelX ? InputCategory::MouseMovement : InputCategory::MouseWheel;
}

void Describe(StructBuilder<BindingRules>& type)
{
	type.Name("BindingRules");
	type.Field("CanRebind", &BindingRules::CanRebind);
	type.Field("CanClear", &BindingRules::CanClear);
	type.Field("Conflict", &BindingRules::Conflict);
	type.Field("Context", &BindingRules::Context);
	type.Field("AllowedCategories", &BindingRules::AllowedCategories);
	type.Field("BlockedCategories", &BindingRules::BlockedCategories);
	type.Field("AllowedControls", &BindingRules::AllowedControls);
	type.Field("BlockedControls", &BindingRules::BlockedControls);
}

void Describe(EnumBuilder<ActionKind>& type)
{
	type.Name("ActionKind").Value("Button", ActionKind::Button).Value("Axis", ActionKind::Axis);
	type.Value("Vector", ActionKind::Vector);
}

void Describe(EnumBuilder<ActionPart>& type)
{
	type.Name("ActionPart").Value("X", ActionPart::X).Value("Y", ActionPart::Y);
}

void Describe(StructBuilder<InputBinding>& type)
{
	type.Name("InputBinding");
	type.Field("Control", &InputBinding::Control, {.IsRequired = true});
	type.Field("Scale", &InputBinding::Scale, {.Note = "-1 turns it around"});
	type.Field("Part", &InputBinding::Part, {.Note = "Of a vector: which of its two numbers it is added to"});
	type.Field("Direction", &InputBinding::Direction);
	type.Field("Player", &InputBinding::Player, {.Note = "0 for all local players", .Min = 0, .Max = 16});
	type.Field("Id", &InputBinding::Id);
	type.Field("Disabled", &InputBinding::Disabled);
}

void Describe(StructBuilder<InputAction>& type)
{
	type.Name("InputAction");
	type.Field("Name", &InputAction::Name, {.IsRequired = true});
	type.Field("Kind", &InputAction::Kind);
	type.Field("DeadZone", &InputAction::DeadZone,
		{.Note = "Sticks tilted less than this count as at rest", .Min = 0, .Max = 0.9});
	type.Field("Bindings", &InputAction::Bindings);
	type.Field("Rules", &InputAction::Rules);
}

void Describe(StructBuilder<InputMap>& type)
{
	type.Name("InputMap");
	type.Field("Actions", &InputMap::Actions);
	type.Field("Players", &InputMap::Players, {.Min = 1, .Max = 16});
	type.Field("Assignment", &InputMap::Assignment);
	type.Field("SharedKeyboard", &InputMap::SharedKeyboard);
	type.Field("JoinButton", &InputMap::JoinButton);
	type.Check(
		[](const InputMap& map) -> Result<void>
		{
			std::set<std::string> names;
			if (DefaultDevice(map.JoinButton) != FirstGamepadId || !IsButton(map.JoinButton))
				return Error{"JoinButton must be a gamepad button"};
			for (const InputAction& action : map.Actions)
			{
				if (action.Name.empty())
					return Error{"an action needs a name"};
				if (!names.insert(action.Name).second)
					return Error{std::format("there are two actions called '{}'", action.Name)};
				std::set<std::string> ids;
				for (const auto& binding : action.Bindings)
					if (!binding.Id.empty() && !ids.insert(binding.Id).second)
						return Error{
							std::format("{} needs distinct binding ids; '{}' occurs twice", action.Name, binding.Id)};
			}
			return {};
		});
}

void InputReader::SetMap(InputMap map)
{
	m_Map = std::move(map);
	for (std::vector<uint32_t>& actions : m_ActionsOf)
		actions.clear();
	m_Next.assign(m_Map.Actions.size(), {});
	for (uint32_t i = 0; i < m_Map.Actions.size(); i++)
	{
		for (const InputBinding& binding : m_Map.Actions[i].Bindings)
			if (std::vector<uint32_t>& actions = m_ActionsOf[static_cast<size_t>(binding.Control)];
				actions.empty() || actions.back() != i)
				actions.push_back(i);
		m_Next[i].Value = Evaluate(m_Map.Actions[i], m_Now);
		m_Next[i].IsDown = glm::length(m_Next[i].Value) >= 0.5f;
	}
	m_States = m_Next;
}

void InputReader::Push(const InputEvent& event)
{
	if (event.Control == InputControl::Count)
	{
		m_Pointer = event.Pointer;
		return;
	}
	const size_t control = static_cast<size_t>(event.Control);
	m_Now[control] = IsMotion(event.Control) ? m_Now[control] + event.Value : event.Value;
	// After every single event, so that two quick taps between two steps are not taken for holding.
	for (const uint32_t action : m_ActionsOf[control])
		Update(action);
}

vec2 InputReader::Evaluate(const InputAction& action, const Values& values)
{
	vec2 stick(0.0f), held(0.0f), moved(0.0f);
	for (const InputBinding& binding : action.Bindings)
	{
		if (binding.Disabled)
			continue;
		const float raw = values[static_cast<size_t>(binding.Control)];
		const float value =
			binding.Scale * (binding.Direction == AxisDirection::Both
									? raw
									: std::max(0.0f, binding.Direction == AxisDirection::Positive ? raw : -raw));
		const int part = action.Kind == ActionKind::Vector ? static_cast<int>(binding.Part) : 0;
		(IsMotion(binding.Control) ? moved : IsButton(binding.Control) ? held : stick)[part] += value;
	}
	// Measured along the stick's own direction, and beginning at 0 where the dead zone ends: no step at its edge.
	const float tilt = glm::length(stick);
	const float beyond = std::clamp((tilt - action.DeadZone) / (1 - action.DeadZone), 0.0f, 1.0f);
	vec2 value = held + (tilt > 0 ? stick / tilt * beyond : vec2(0.0f));
	if (const float length = glm::length(value); length > 1)
		value /= length;
	return value + moved;
}

void InputReader::Update(size_t action)
{
	ActionState& state = m_Next[action];
	state.Value = Evaluate(m_Map.Actions[action], m_Now);
	const bool isDown = glm::length(state.Value) >= 0.5f;
	state.WasPressed |= isDown && !state.IsDown;
	state.WasReleased |= !isDown && state.IsDown;
	state.IsDown = isDown;
}

void InputReader::Step()
{
	m_States = m_Next;
	m_Shown = m_Now;
	for (ActionState& state : m_Next)
		state.WasPressed = state.WasReleased = false;
	// What moved has been told; from here it is counted anew.
	for (size_t control = static_cast<size_t>(InputControl::MouseX); control < s_InputControlCount; control++)
	{
		if (m_Now[control] == 0)
			continue;
		m_Now[control] = 0;
		for (const uint32_t action : m_ActionsOf[control])
			Update(action);
	}
}

const ActionState* InputReader::Find(std::string_view action) const
{
	const auto found = std::ranges::find(m_Map.Actions, action, &InputAction::Name);
	return found == m_Map.Actions.end() ? nullptr : &m_States[found - m_Map.Actions.begin()];
}

} // namespace Engine
