#include "Engine/Core/Log.h"
#include "Engine/Input/PlayerInput.h"
#include "Engine/Reflect/Value.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine
{

void Describe(StructBuilder<RebindOptions>& type)
{
	type.Name("RebindOptions");
	type.Field("Action", &RebindOptions::Action, {.IsRequired = true});
	type.Field("Binding", &RebindOptions::Binding, {.Note = "Id from Input.Bindings", .IsRequired = true});
	type.Field("Player", &RebindOptions::Player, {.Min = 1});
	type.Field("Device", &RebindOptions::Device, {.Min = 0});
	type.Field("Timeout", &RebindOptions::Timeout, {.Note = "Seconds, zero waits indefinitely", .Min = 0});
	type.Field("AxisThreshold", &RebindOptions::AxisThreshold, {.Min = 0, .Max = 1});
	type.Field("ReleaseThreshold", &RebindOptions::ReleaseThreshold, {.Min = 0, .Max = 1});
}

void Describe(StructBuilder<RebindResult>& type)
{
	type.Name("RebindResult");
	type.Field("Status", &RebindResult::Status);
	type.Field("Error", &RebindResult::Error);
	type.Field("Message", &RebindResult::Message);
	type.Field("Control", &RebindResult::Control);
	type.Field("Category", &RebindResult::Category);
	type.Field("OtherAction", &RebindResult::OtherAction);
	type.Field("OtherBinding", &RebindResult::OtherBinding);
}

namespace
{

template <class T>
bool Contains(const std::vector<T>& list, T value)
{
	return std::ranges::find(list, value) != list.end();
}

std::string Refusal(const BindingRules& rules, InputControl control)
{
	const InputCategory category = CategoryOf(control);
	if (!rules.CanRebind)
		return "ActionLocked";
	if (Contains(rules.BlockedControls, control))
		return "BlockedControl";
	if (Contains(rules.BlockedCategories, category))
		return "BlockedCategory";
	if ((!rules.AllowedControls.empty() && !Contains(rules.AllowedControls, control)) ||
		(!rules.AllowedCategories.empty() && !Contains(rules.AllowedCategories, category)))
		return "ControlNotAllowed";
	return {};
}

bool Overlaps(const InputBinding& a, const InputBinding& b)
{
	return !a.Disabled && !b.Disabled && a.Control == b.Control &&
		   (a.Direction == b.Direction || a.Direction == AxisDirection::Both || b.Direction == AxisDirection::Both);
}

// A project update can invalidate one half of a swap. Undo just the overrides that now collide, including
// any that depended on the newly restored slots. Existing overlaps in the developer's layout are preserved.
void RestoreConflicts(InputMap& map, const InputMap& defaults)
{
	bool restored;
	do
	{
		restored = false;
		for (size_t i = 0; i < map.Actions.size(); ++i)
		{
			auto& action = map.Actions[i];
			if (action.Rules.Conflict == BindingConflict::Allow)
				continue;
			for (size_t j = 0; j < action.Bindings.size(); ++j)
			{
				auto& slot = action.Bindings[j];
				const auto& original = defaults.Actions[i].Bindings[j];
				if (slot.Disabled ||
					(!original.Disabled && slot.Control == original.Control && slot.Direction == original.Direction))
					continue;
				for (const auto& other : map.Actions)
					if (other.Rules.Context == action.Rules.Context &&
						std::ranges::any_of(other.Bindings, [&](const InputBinding& candidate)
							{ return &candidate != &slot && Overlaps(candidate, slot); }))
					{
						slot = original;
						restored = true;
						break;
					}
			}
		}
	} while (restored);
}

InputBinding* Slot(InputMap& map, std::string_view action, std::string_view id)
{
	auto found = std::ranges::find(map.Actions, action, &InputAction::Name);
	if (found == map.Actions.end())
		return nullptr;
	auto binding = std::ranges::find(found->Bindings, id, &InputBinding::Id);
	return binding == found->Bindings.end() ? nullptr : &*binding;
}

} // namespace

std::vector<InputBinding> PlayerInput::Bindings(int player, std::string_view action) const
{
	if (const Player* local = At(player))
	{
		const auto& actions = local->Current().Actions;
		auto found = std::ranges::find(actions, action, &InputAction::Name);
		if (found != actions.end())
			return found->Bindings;
	}
	return {};
}

Result<void> PlayerInput::CheckTarget(const RebindOptions& options) const
{
	if (IsListening())
		return Error{"finish or cancel the current binding first"};
	const Player* player = At(options.Player);
	if (!player)
		return Error{std::format("choose a local player from 1 to {}", Count())};
	const auto& actions = player->Current().Actions;
	const auto action = std::ranges::find(actions, options.Action, &InputAction::Name);
	if (action == actions.end())
		return Error{"choose an existing action, not " + options.Action};
	if (!action->Rules.CanRebind)
		return Error{options.Action + " has locked bindings"};
	const auto slot = std::ranges::find(action->Bindings, options.Binding, &InputBinding::Id);
	if (slot == action->Bindings.end())
		return Error{"choose a binding id from " + options.Action};
	if (options.Device && (!Owns(options.Player, options.Device) ||
							  std::min(options.Device, FirstGamepadId) != DefaultDevice(slot->Control)))
		return Error{"choose an assigned device of the binding's kind"};
	if (!(options.Timeout >= 0 && std::isfinite(options.Timeout) && options.ReleaseThreshold >= 0 &&
			options.ReleaseThreshold < options.AxisThreshold && options.AxisThreshold <= 1))
		return Error{"use a nonnegative timeout and 0 <= ReleaseThreshold < AxisThreshold <= 1"};
	return {};
}

Result<void> PlayerInput::Begin(const RebindOptions& options)
{
	if (auto checked = CheckTarget(options); !checked)
		return checked;
	m_Request = options;
	m_Candidate = *Slot(At(options.Player)->Current(), options.Action, options.Binding);
	m_AlreadyDown.clear();
	for (const auto& [key, value] : m_Raw)
		if (std::abs(value) > options.ReleaseThreshold)
			m_AlreadyDown.insert(key);
	m_Elapsed = 0;
	m_State = {.Status = "Listening"};
	return {};
}

bool PlayerInput::IsListening() const
{
	return m_State.Status == "Listening" || m_State.Status == "InvalidInput" || m_State.Status == "Conflict";
}

void PlayerInput::Cancel()
{
	if (IsListening())
		m_State = {.Status = "Cancelled"};
}

void PlayerInput::Invalid(std::string error, std::string message)
{
	m_State.Error = std::move(error);
	m_State.Message = std::move(message);
	m_State.Status = "InvalidInput";
}

bool PlayerInput::Capture(InputEvent& event)
{
	const auto control = event.Control;
	const int kind = DefaultDevice(control);
	if (!event.Device)
		event.Device = kind;
	if (std::min(event.Device, FirstGamepadId) != kind)
		return true;
	if (kind == FirstGamepadId && std::ranges::find(m_Devices, event.Device, &InputDevice::Id) == m_Devices.end())
		Connect({event.Device, "Gamepad", {}}); // Injected input need not be preceded by a hardware poll.
	if (control == InputControl::Count)
		return false;
	const Key key{event.Device, control};
	const float magnitude = std::abs(event.Value);
	const float before = IsMotion(control) ? 0 : std::abs(std::exchange(m_Raw[key], event.Value));
	if (auto held = m_Suppressed.find(key); held != m_Suppressed.end())
	{
		if (magnitude <= held->second)
			m_Suppressed.erase(held);
		return true;
	}
	if (IsListening() && m_State.Status != "Conflict")
	{
		if (m_AlreadyDown.contains(key))
		{
			if (magnitude <= m_Request.ReleaseThreshold)
				m_AlreadyDown.erase(key);
			return false;
		}
		if (control == InputControl::Escape && magnitude > 0)
		{
			Cancel();
			m_Suppressed[key] = 0;
			return true;
		}
		if (DefaultDevice(m_Candidate.Control) == kind && Owns(m_Request.Player, event.Device) &&
			(!m_Request.Device || event.Device == m_Request.Device))
		{
			if (!IsMotion(control) && magnitude == 0)
				return false;
			if (CategoryOf(control) == InputCategory::MouseMovement ||
				magnitude < (IsMotion(control) ? 0.01f : m_Request.AxisThreshold))
				return true;
			if (!IsMotion(control))
				m_Suppressed[key] = m_Request.ReleaseThreshold;
			m_Candidate.Control = control;
			m_Candidate.Disabled = false;
			const auto& actions = At(m_Request.Player)->Current().Actions;
			const auto& action = *std::ranges::find(actions, m_Request.Action, &InputAction::Name);
			m_Candidate.Direction =
				action.Kind == ActionKind::Button &&
						(CategoryOf(control) == InputCategory::GamepadStickAxis || IsMotion(control))
					? (event.Value > 0 ? AxisDirection::Positive : AxisDirection::Negative)
					: AxisDirection::Both;
			static_cast<void>(Apply(action.Rules.Conflict));
			return true;
		}
	}
	if (kind == FirstGamepadId)
	{
		auto pad = std::ranges::find(m_Devices, event.Device, &InputDevice::Id);
		if (!pad->Player)
		{
			if (m_Assignment == AssignmentMode::Join && control == m_JoinButton && magnitude > 0 && !before)
				if (const int player = FreePlayer())
					static_cast<void>(Assign(event.Device, player));
			return true;
		}
	}
	return false;
}

Result<void> PlayerInput::Bind(const RebindOptions& options, InputControl control, AxisDirection direction)
{
	if (auto good = Begin(options); !good)
		return good;
	auto& actions = At(options.Player)->Current().Actions;
	m_Candidate.Control = control;
	m_Candidate.Direction = direction;
	m_Candidate.Disabled = false;
	auto result = Apply(std::ranges::find(actions, options.Action, &InputAction::Name)->Rules.Conflict);
	if (!result)
		m_State.Status = "Rejected";
	return result;
}

Result<void> PlayerInput::Resolve(BindingConflict choice)
{
	if (m_State.Status != "Conflict" || (choice != BindingConflict::Swap && choice != BindingConflict::Replace))
		return Error{"use Swap or Replace during a conflict, or cancel"};
	auto result = Apply(choice);
	if (!result)
		m_State.Status = "Conflict";
	return result;
}

Result<void> PlayerInput::Apply(BindingConflict policy)
{
	Player& local = *At(m_Request.Player);
	auto& actions = local.Current().Actions;
	auto& action = *std::ranges::find(actions, m_Request.Action, &InputAction::Name);
	auto& old = *Slot(local.Current(), m_Request.Action, m_Request.Binding);
	const auto control = m_Candidate.Control;
	m_State = {.Status = "Listening"};
	const auto reject = [&](std::string error, std::string message) -> Result<void>
	{
		Invalid(std::move(error), std::move(message));
		return Error{m_State.Message};
	};
	if (control >= InputControl::Count || DefaultDevice(control) != DefaultDevice(old.Control))
		return reject("WrongDeviceType", "Choose a control of the binding's device type.");
	m_State.Control = ToJson(control).AsString();
	m_State.Category = ToJson(CategoryOf(control)).AsString();
	if (auto error = Refusal(action.Rules, control); !error.empty())
		return reject(
			error, std::format("{} ({}) is not allowed for {}.", m_State.Control, m_State.Category, action.Name));
	if (IsButton(control) && m_Candidate.Direction != AxisDirection::Both)
		return reject("IncompatibleAction", "A button has no axis direction.");
	InputBinding* other = nullptr;
	const InputAction* otherAction = nullptr;
	if (policy != BindingConflict::Allow &&
		(old.Disabled || old.Control != control || old.Direction != m_Candidate.Direction))
	{
		for (Player& player : m_Players)
		{
			if (&local != &player && (DefaultDevice(control) != KeyboardId || !local.Defaults.SharedKeyboard))
				continue;
			for (auto& each : player.Current().Actions)
			{
				if (each.Rules.Context != action.Rules.Context)
					continue;
				for (auto& slot : each.Bindings)
					if (&slot != &old && Overlaps(slot, m_Candidate))
					{
						if (&local != &player || other || each.Rules.Conflict == BindingConflict::Reject)
							return reject("AlreadyBound", "This control is in use by " + each.Name + ".");
						other = &slot;
						otherAction = &each;
					}
			}
		}
	}
	if (other)
	{
		m_State.OtherAction = otherAction->Name;
		m_State.OtherBinding = other->Id;
		const auto& rules = otherAction->Rules;
		if (!rules.CanRebind || policy == BindingConflict::Reject)
			return reject("AlreadyBound", "This control is in use by " + otherAction->Name + ".");
		if (policy == BindingConflict::Ask)
		{
			m_State.Status = "Conflict";
			return {};
		}
		if (policy == BindingConflict::Swap)
		{
			if (old.Disabled || !Refusal(rules, old.Control).empty())
				return reject("CannotSwap", "The other action cannot accept this binding.");
			other->Control = old.Control;
			other->Direction = old.Direction;
		}
		else
		{
			if (!rules.CanClear)
				return reject("RequiredBinding", "The other binding cannot be cleared.");
			other->Disabled = true;
		}
	}
	old = m_Candidate;
	local.Changed = true;
	m_State.Status = "Completed";
	return {};
}

Result<void> PlayerInput::Clear(const RebindOptions& options)
{
	if (auto checked = CheckTarget(options); !checked)
		return checked;
	Player& player = *At(options.Player);
	auto& actions = player.Current().Actions;
	if (!std::ranges::find(actions, options.Action, &InputAction::Name)->Rules.CanClear)
		return Error{options.Action + " must stay bound"};
	Slot(player.Current(), options.Action, options.Binding)->Disabled = true;
	player.Changed = true;
	return {};
}

Result<void> PlayerInput::Reset(int player, std::string_view action)
{
	Player* local = At(player);
	if (!local || IsListening())
		return Error{"choose a local player and finish rebinding first"};
	if (action.empty())
		local->Current() = local->Defaults;
	else
	{
		auto found = std::ranges::find(local->Defaults.Actions, action, &InputAction::Name);
		if (found == local->Defaults.Actions.end())
			return Error{"choose an existing action"};
		*std::ranges::find(local->Current().Actions, action, &InputAction::Name) = *found;
		RestoreConflicts(local->Current(), local->Defaults);
	}
	local->Changed = true;
	return {};
}

std::vector<std::string> PlayerInput::Profiles(int player) const
{
	std::vector<std::string> names;
	if (const auto* local = At(player))
		for (const auto& [name, map] : local->Profiles)
			names.push_back(name);
	return names;
}

Result<void> PlayerInput::SetDeadZone(int player, std::string_view action, float zone)
{
	auto* local = At(player);
	if (!local || !(zone >= 0 && zone <= 0.9f))
		return Error{"choose a local player and a dead zone between 0 and 0.9"};
	auto& actions = local->Current().Actions;
	auto found = std::ranges::find(actions, action, &InputAction::Name);
	if (found == actions.end() || !found->Rules.CanRebind)
		return Error{"choose an unlocked action"};
	found->DeadZone = zone;
	local->Changed = true;
	return {};
}

std::string PlayerInput::Profile(int player) const
{
	const auto* local = At(player);
	return local ? local->Selected : "";
}

Result<void> PlayerInput::Select(int player, const std::string& name)
{
	auto* local = At(player);
	if (!local || IsListening() || name.empty() || name.size() > 128)
		return Error{"finish rebinding and choose a local player and a profile name of 1 to 128 bytes"};
	local->Profiles.try_emplace(name, local->Defaults);
	local->Selected = name;
	local->Changed = true;
	return {};
}

namespace
{
struct BindingChange
{
	std::string Action, Id;
	InputControl Control = InputControl::Space;
	AxisDirection Direction = AxisDirection::Both;
	bool Disabled = false;
};
void Describe(StructBuilder<BindingChange>& type)
{
	type.Name("BindingChange");
	type.Field("Action", &BindingChange::Action, {.IsRequired = true});
	type.Field("Id", &BindingChange::Id, {.IsRequired = true});
	type.Field("Control", &BindingChange::Control, {.IsRequired = true});
	type.Field("Direction", &BindingChange::Direction);
	type.Field("Disabled", &BindingChange::Disabled);
}

struct DeadZoneChange
{
	std::string Action;
	float Value = 0;
};
void Describe(StructBuilder<DeadZoneChange>& type)
{
	type.Name("DeadZoneChange");
	type.Field("Action", &DeadZoneChange::Action, {.IsRequired = true});
	type.Field("Value", &DeadZoneChange::Value, {.Min = 0, .Max = 0.9, .IsRequired = true});
}

struct SavedProfile
{
	int Player = 1;
	std::string Name;
	bool Selected = false;
	std::vector<BindingChange> Changes;
	std::vector<DeadZoneChange> DeadZones;
};
void Describe(StructBuilder<SavedProfile>& type)
{
	type.Name("SavedProfile");
	type.Field("Player", &SavedProfile::Player, {.IsRequired = true});
	type.Field("Name", &SavedProfile::Name, {.IsRequired = true});
	type.Field("Selected", &SavedProfile::Selected);
	type.Field("Changes", &SavedProfile::Changes);
	type.Field("DeadZones", &SavedProfile::DeadZones);
}
} // namespace

Result<void> PlayerInput::Save() const
{
	if (m_File.empty())
		return Error{"the game has no input preferences path"};
	std::vector<SavedProfile> profiles;
	for (int number = 1; number <= Count(); ++number)
	{
		const Player& player = *At(number);
		for (const auto& [name, map] : player.Profiles)
		{
			SavedProfile profile{number, name, name == player.Selected, {}};
			for (size_t i = 0; i < map.Actions.size(); ++i)
			{
				const auto& action = map.Actions[i];
				if (action.DeadZone != player.Defaults.Actions[i].DeadZone)
					profile.DeadZones.push_back({action.Name, action.DeadZone});
				for (size_t j = 0; j < action.Bindings.size(); ++j)
				{
					const auto& binding = action.Bindings[j];
					const auto& original = player.Defaults.Actions[i].Bindings[j];
					if (binding.Control != original.Control || binding.Direction != original.Direction ||
						binding.Disabled != original.Disabled)
						profile.Changes.push_back(
							{action.Name, binding.Id, binding.Control, binding.Direction, binding.Disabled});
				}
			}
			profiles.push_back(std::move(profile));
		}
	}
	return WriteJsonFile(m_File, Json::MakeObject({{"Version", 1}, {"Profiles", ToJson(profiles)}}));
}

void PlayerInput::Load()
{
	std::error_code ec;
	if (m_File.empty() || !std::filesystem::exists(m_File, ec))
		return;
	const auto json = ReadJsonFile(m_File);
	if (!json || !json->IsObject() || !json->Find("Version") || *json->Find("Version") != Json(1) ||
		!json->Find("Profiles"))
	{
		Log::Warning("Input", "Cannot read input preferences; using project defaults");
		return;
	}
	auto profiles = FromJson<std::vector<SavedProfile>>(*json->Find("Profiles"), "Profiles");
	if (!profiles)
	{
		Log::Warning("Input", "{}", profiles.GetError().Describe());
		return;
	}
	for (const auto& profile : *profiles)
	{
		auto* player = At(profile.Player);
		if (!player || profile.Name.empty() || profile.Name.size() > 128)
			continue;
		InputMap map = player->Defaults;
		for (const auto& zone : profile.DeadZones)
		{
			auto action = std::ranges::find(map.Actions, zone.Action, &InputAction::Name);
			if (action != map.Actions.end() && action->Rules.CanRebind)
				action->DeadZone = zone.Value;
		}
		for (const auto& change : profile.Changes)
		{
			auto* slot = Slot(map, change.Action, change.Id);
			if (!slot || DefaultDevice(slot->Control) != DefaultDevice(change.Control))
				continue;
			const auto& rules = std::ranges::find(map.Actions, change.Action, &InputAction::Name)->Rules;
			if (!Refusal(rules, change.Control).empty() || (change.Disabled && !rules.CanClear) ||
				(IsButton(change.Control) && change.Direction != AxisDirection::Both))
				continue;
			slot->Control = change.Control;
			slot->Direction = change.Direction;
			slot->Disabled = change.Disabled;
		}
		RestoreConflicts(map, player->Defaults);
		player->Profiles[profile.Name] = std::move(map);
		if (profile.Selected)
			player->Selected = profile.Name;
	}
}

} // namespace Engine
