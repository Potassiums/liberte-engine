#include "Engine/Input/InputMap.h"

#include <algorithm>
#include <format>
#include <set>

namespace Engine
{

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
}

void Describe(StructBuilder<InputAction>& type)
{
	type.Name("InputAction");
	type.Field("Name", &InputAction::Name, {.IsRequired = true});
	type.Field("Kind", &InputAction::Kind);
	type.Field("DeadZone", &InputAction::DeadZone,
		{.Note = "Sticks tilted less than this count as at rest", .Min = 0, .Max = 0.9});
	type.Field("Bindings", &InputAction::Bindings);
}

void Describe(StructBuilder<InputMap>& type)
{
	type.Name("InputMap");
	type.Field("Actions", &InputMap::Actions);
	type.Check(
		[](const InputMap& map) -> Result<void>
		{
			std::set<std::string> names;
			for (const InputAction& action : map.Actions)
			{
				if (action.Name.empty())
					return Error{"an action needs a name"};
				if (!names.insert(action.Name).second)
					return Error{std::format("there are two actions called '{}'", action.Name)};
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
		const float value = values[static_cast<size_t>(binding.Control)] * binding.Scale;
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
