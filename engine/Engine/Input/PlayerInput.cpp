#include "Engine/Input/PlayerInput.h"
#include "Engine/Reflect/Value.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>

namespace Engine
{

void Describe(StructBuilder<InputDevice>& type)
{
	type.Name("InputDevice");
	type.Field("Id", &InputDevice::Id);
	type.Field("Player", &InputDevice::Player);
	type.Field("Type", &InputDevice::Type);
	type.Field("Name", &InputDevice::Name);
	type.Field("Guid", &InputDevice::Guid);
}

PlayerInput::PlayerInput(const InputMap& defaults, std::filesystem::path preferences)
	: m_Players(static_cast<size_t>(defaults.Players)),
	  m_Assignment(defaults.Assignment),
	  m_JoinButton(defaults.JoinButton),
	  m_File(std::move(preferences))
{
	m_Devices = {
		{KeyboardId, defaults.SharedKeyboard ? 0 : 1, "Keyboard", "Keyboard", {}}, {MouseId, 1, "Mouse", "Mouse", {}}};
	for (int number = 1; number <= Count(); ++number)
	{
		Player& player = *At(number);
		player.Defaults = defaults;
		for (auto& action : player.Defaults.Actions)
		{
			std::erase_if(action.Bindings,
				[number](const InputBinding& binding) { return binding.Player != 0 && binding.Player != number; });
			// Old projects have no slot names. Keep them stable across reordering unrelated controls.
			std::set<std::string> ids;
			for (const auto& binding : action.Bindings)
				ids.insert(binding.Id);
			for (auto& binding : action.Bindings)
				if (binding.Id.empty())
				{
					const std::string base = ToJson(binding.Control).AsString();
					binding.Id = base;
					for (int index = 2; !ids.insert(binding.Id).second; ++index)
						binding.Id = std::format("{}{}", base, index);
				}
		}
		player.Profiles.emplace(player.Selected, player.Defaults);
	}
	Load();
	for (Player& player : m_Players)
		player.Reader.SetMap(player.Current());
}

PlayerInput::Player* PlayerInput::At(int player)
{
	return player > 0 && player <= Count() ? &m_Players[static_cast<size_t>(player - 1)] : nullptr;
}

const PlayerInput::Player* PlayerInput::At(int player) const
{
	return player > 0 && player <= Count() ? &m_Players[static_cast<size_t>(player - 1)] : nullptr;
}

const InputReader* PlayerInput::ForPlayer(int player) const
{
	const Player* local = At(player);
	return local ? &local->Reader : nullptr;
}

bool PlayerInput::Owns(int player, int device) const
{
	auto found = std::ranges::find(m_Devices, device, &InputDevice::Id);
	return found != m_Devices.end() && (found->Player == player || (device == KeyboardId && !found->Player));
}

int PlayerInput::FreePlayer() const
{
	for (int i = 1; i <= Count(); ++i)
		if (std::ranges::none_of(m_Devices,
				[i](const InputDevice& device) { return device.Id >= FirstGamepadId && device.Player == i; }))
			return i;
	return 0;
}

void PlayerInput::Connect(const GamepadInfo& pad)
{
	if (pad.Id < FirstGamepadId || std::ranges::find(m_Devices, pad.Id, &InputDevice::Id) != m_Devices.end())
		return;
	const int owner = m_Assignment == AssignmentMode::Automatic ? FreePlayer() : 0;
	m_Devices.push_back({pad.Id, owner, "Gamepad", pad.Name, pad.Guid});
}

std::string PlayerInput::DisplayName(InputControl control, int device) const
{
	auto found = std::ranges::find(m_Devices, device, &InputDevice::Id);
	if (found != m_Devices.end() && found->Id >= FirstGamepadId)
	{
		std::string name = found->Name;
		std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		const auto has = [&](std::string_view part) { return name.find(part) != std::string::npos; };
		const bool sony = has("playstation") || has("dualsense") || has("dualshock") || has("ps4") || has("ps5");
		const bool nintendo = has("nintendo") || has("switch");
		if (sony || nintendo || has("xbox") || has("xinput"))
		{
			using enum InputControl;
			static constexpr std::array controls = {GamepadSouth, GamepadEast, GamepadWest, GamepadNorth,
				GamepadLeftBumper, GamepadRightBumper, GamepadLeftTrigger, GamepadRightTrigger};
			static constexpr std::array xbox = {"A", "B", "X", "Y", "LB", "RB", "LT", "RT"};
			static constexpr std::array ps = {"Cross", "Circle", "Square", "Triangle", "L1", "R1", "L2", "R2"};
			static constexpr std::array ns = {"B", "A", "Y", "X", "L", "R", "ZL", "ZR"};
			for (size_t i = 0; i < controls.size(); ++i)
				if (controls[i] == control)
					return (sony ? ps : nintendo ? ns : xbox)[i];
		}
	}
	return ToJson(control).AsString();
}

void PlayerInput::Release(int device)
{
	for (auto& [key, value] : m_Game)
		if (key.first == device && value != 0)
			Route({key.second, 0, {}, device});
	std::erase_if(m_Paused, [device](const auto& pair) { return pair.first.first == device; });
}

void PlayerInput::ReleaseAll()
{
	Cancel();
	for (const auto& device : m_Devices)
		Release(device.Id);
	m_Raw.clear();
	m_Suppressed.clear();
}

void PlayerInput::Disconnect(int id)
{
	if (id < FirstGamepadId)
		return;
	if (IsListening() && Owns(m_Request.Player, id) &&
		(m_Request.Device == id || (!m_Request.Device && DefaultDevice(m_Candidate.Control) == FirstGamepadId)))
		m_State = {.Status = "DeviceDisconnected"};
	Release(id);
	std::erase_if(m_Devices, [id](const auto& d) { return d.Id == id; });
	const auto fromDevice = [id](const auto& pair) { return pair.first.first == id; };
	std::erase_if(m_Raw, fromDevice);
	std::erase_if(m_Game, fromDevice);
	std::erase_if(m_Suppressed, fromDevice);
	std::erase_if(m_AlreadyDown, [id](const Key& key) { return key.first == id; });
}

Result<void> PlayerInput::Assign(int device, int player)
{
	auto found = std::ranges::find(m_Devices, device, &InputDevice::Id);
	if (found == m_Devices.end() || device < FirstGamepadId)
		return Error{"choose a connected gamepad"};
	if (player && !At(player))
		return Error{std::format("choose player 1 to {} or 0 to unassign", Count())};
	if (found->Player != player)
	{
		if (IsListening() && Owns(m_Request.Player, device))
			Cancel();
		Release(device);
		for (const auto& [key, value] : m_Raw)
			if (key.first == device && std::abs(value) > 0.25f)
				m_Suppressed[key] = 0.25f;
		found->Player = player;
	}
	return {};
}

void PlayerInput::Route(const InputEvent& event)
{
	const bool persistent = event.Control < InputControl::MouseX;
	if (persistent)
		m_Game[{event.Device, event.Control}] = event.Value;
	for (int i = 1; i <= Count(); ++i)
	{
		if (!Owns(i, event.Device))
			continue;
		InputEvent combined = event;
		// Letting go on one of two assigned pads must not release the other.
		if (persistent && event.Device >= FirstGamepadId)
			for (const auto& device : m_Devices)
				if (device.Player == i && device.Id >= FirstGamepadId && device.Id != event.Device)
				{
					auto other = m_Game.find({device.Id, event.Control});
					if (other != m_Game.end() && std::abs(other->second) > std::abs(combined.Value))
						combined.Value = other->second;
				}
		// Pointer positions are also the origin for the next injected motion between ticks.
		Player& player = *At(i);
		if (event.Control == InputControl::Count)
			player.Reader.Push(combined);
		else
			player.Pending.push_back(combined);
	}
}

void PlayerInput::Deliver(const InputEvent& event)
{
	auto held = m_Paused.find({event.Device, event.Control});
	if (held != m_Paused.end())
		held->second = event.Value;
	else
		Route(event);
}

void PlayerInput::Step(double seconds, bool paused)
{
	if (IsListening() && m_Request.Timeout > 0 && (m_Elapsed += seconds) >= m_Request.Timeout)
		m_State = {.Status = "TimedOut"};
	if (!paused && !m_Paused.empty())
		for (const auto& [key, value] : std::exchange(m_Paused, {}))
			Route({key.second, value, {}, key.first});
	for (Player& player : m_Players)
	{
		// SetMap rebuilds the action states. Feed every transition afterwards, including taps between ticks.
		if (std::exchange(player.Changed, false))
			player.Reader.SetMap(player.Current());
		for (const auto& event : player.Pending)
			player.Reader.Push(event);
		player.Pending.clear();
		player.Reader.Step();
	}
}

void PlayerInput::Pause()
{
	for (const auto& [key, value] : m_Game)
		if (std::abs(value) >= 0.5f)
			m_Paused[key] = value;
}

} // namespace Engine
