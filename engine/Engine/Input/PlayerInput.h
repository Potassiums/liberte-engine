#pragma once
#include "Engine/Input/InputMap.h"

#include <filesystem>
#include <set>
#include <span>

namespace Engine
{

struct InputDevice
{
	int Id = 0, Player = 0; // Zero player: unassigned, or the shared keyboard.
	std::string Type, Name, Guid;
};
void Describe(StructBuilder<InputDevice>& type);

struct RebindOptions
{
	std::string Action, Binding;
	int Player = 1, Device = 0; // Zero listens to any assigned device of the slot's kind.
	float Timeout = 0, AxisThreshold = 0.65f, ReleaseThreshold = 0.25f;
};
void Describe(StructBuilder<RebindOptions>& type);

struct RebindResult
{
	std::string Status = "Idle", Error, Message, Control, Category, OtherAction, OtherBinding;
};
void Describe(StructBuilder<RebindResult>& type);

// Physical devices and profiles belong to this machine. The game decides whose turn or match slot a player owns.
class PlayerInput final : public InputView
{
public:
	explicit PlayerInput(const InputMap& defaults, std::filesystem::path preferences = {});
	const InputReader* ForPlayer(int player) const override;
	const ActionState* Find(std::string_view action) const override { return ForPlayer(1)->Find(action); }
	float ValueOf(InputControl control) const override { return ForPlayer(1)->ValueOf(control); }
	vec2 Pointer() const override { return ForPlayer(1)->Pointer(); }
	const InputMap& Map() const { return ForPlayer(1)->Map(); }
	int Count() const { return static_cast<int>(m_Players.size()); }
	const std::vector<InputDevice>& Devices() const { return m_Devices; }
	void Connect(const GamepadInfo& pad);
	void Disconnect(int id);
	Result<void> Assign(int device, int player); // Player zero unassigns the pad.

	// Normalize the source and give a pending binding first refusal, before the interface sees it.
	bool Capture(InputEvent& event);
	void Deliver(const InputEvent& event);
	void Step(double seconds, bool paused);
	void Pause();
	void ReleaseAll();

	Result<void> Begin(const RebindOptions& options);
	bool IsListening() const;
	const RebindResult& State() const { return m_State; }
	void Cancel();
	Result<void> Resolve(BindingConflict choice);
	Result<void> Bind(
		const RebindOptions& options, InputControl control, AxisDirection direction = AxisDirection::Both);
	Result<void> Clear(const RebindOptions& options);
	Result<void> Reset(int player, std::string_view action = {});
	std::vector<InputBinding> Bindings(int player, std::string_view action) const;
	std::string DisplayName(InputControl control, int device) const;
	Result<void> SetDeadZone(int player, std::string_view action, float zone);
	std::vector<std::string> Profiles(int player) const;
	std::string Profile(int player) const;
	Result<void> Select(int player, const std::string& name);
	Result<void> Save() const;

private:
	using Key = std::pair<int, InputControl>;
	struct Player
	{
		InputReader Reader;
		std::vector<InputEvent> Pending;
		InputMap Defaults;
		std::string Selected = "Default";
		std::map<std::string, InputMap> Profiles;
		bool Changed = false;
		InputMap& Current() { return Profiles.at(Selected); }
		const InputMap& Current() const { return Profiles.at(Selected); }
	};
	Player* At(int player);
	const Player* At(int player) const;
	bool Owns(int player, int device) const;
	int FreePlayer() const;
	void Route(const InputEvent& event);
	void Release(int device);
	void Load();
	Result<void> CheckTarget(const RebindOptions& options) const;
	Result<void> Apply(BindingConflict policy);
	void Invalid(std::string error, std::string message);

	std::vector<Player> m_Players;
	std::vector<InputDevice> m_Devices;
	AssignmentMode m_Assignment;
	InputControl m_JoinButton;
	std::filesystem::path m_File;
	std::map<Key, float> m_Raw, m_Game, m_Paused;
	std::map<Key, float> m_Suppressed;
	std::set<Key> m_AlreadyDown;
	RebindOptions m_Request;
	RebindResult m_State;
	InputBinding m_Candidate;
	double m_Elapsed = 0;
};

} // namespace Engine
