#pragma once
// A game that runs: a world of its own, its input, and what happens in each step. The editor plays with it and so does
// an exported game.
//
// It moves in steps of always the same length, so that the same input gives the same game on every machine. Nothing in
// here asks what time it is: whoever runs it says how much has passed, or asks for steps.
#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Audio/AudioWorld.h"
#include "Engine/Game/Project.h"
#include "Engine/Input/PlayerInput.h"
#include "Engine/Interface/InterfacePlay.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Script/ScriptWorld.h"
#include "Engine/World/PrefabBook.h"
#include "Engine/World/World.h"

#include <functional>
#include <map>
#include <memory>

namespace Engine
{

struct StepContext
{
	World& Content;
	AssetDatabase& Assets;
	PlayerInput& Input;
	InterfacePlay& Interface;
	PhysicsWorld& Physics;
	AudioWorld& Audio;
	ScriptWorld& Scripts;
	float Seconds = 0; // How long the step is.
	uint64_t Step = 0; // From 1. Those in which the game stands still do not count.
};

// Does something in every step: moves bodies, calls scripts.
struct System
{
	std::string Name;
	std::string Owner; // The plugin's id; empty for the engine's own.
	std::function<void(StepContext&)> Run;
	bool GoesOnInPause = false; // Also while the game stands still behind a Pause Menu.
};

class Simulation
{
public:
	// The systems run in the order given. Copies of prefabs become ordinary entities.
	Simulation(std::unique_ptr<World> content, AssetDatabase& assets, const ProjectSettings& settings,
		std::vector<System> systems, ScriptOptions scripts = {}, std::filesystem::path inputPreferences = {});

	// What is for the interface does not reach the game's actions.
	void Push(const InputEvent& event);
	void SetGamepads(std::span<const GamepadInfo> pads);
	void ReleaseInput();
	void Step();
	// Takes the steps that fit into the time that has passed since the last call; what is left counts for the next.
	void Advance(double seconds);
	// How long it is until the next step is due, for whoever has nothing else to do until then.
	double SecondsToNextStep() const { return m_StepSeconds - m_Left; }

	const World& Content() const { return *m_Content; }
	World& Content() { return *m_Content; } // What is changed between two steps, the next one sees.
	const PlayerInput& Input() const { return m_Input; }
	PlayerInput& Input() { return m_Input; }
	const InterfacePlay& Interface() const { return m_Interface; }
	InterfacePlay& Interface() { return m_Interface; } // For whoever shows the game: to say how large the picture is.
	const PhysicsWorld& Physics() const { return m_Physics; }
	const AudioWorld& Audio() const { return m_Audio; }
	AudioWorld& Audio() { return m_Audio; } // For whoever plays it: to turn the music down.
	const ScriptWorld& Scripts() const { return m_Scripts; }
	ScriptWorld& Scripts() { return m_Scripts; }
	bool WantsToQuit() const { return m_Scripts.WantsToQuit(); }
	uint64_t StepCount() const { return m_StepCount; } // All that were taken.
	// Of the game's own time, which stands still behind a Pause Menu.
	double Seconds() const { return static_cast<double>(m_WorldStep) * m_StepSeconds; }

private:
	// After a longer pause (a breakpoint, a computer that slept) the rest is let go, not made up for in one go.
	static constexpr double s_MostSecondsAtOnce = 0.25;

	std::unique_ptr<World> m_Content;
	AssetDatabase& m_Assets;
	PrefabBook m_Prefabs; // For what scripts put into the world.
	PhysicsWorld m_Physics;
	AudioWorld m_Audio;
	std::vector<System> m_Systems;
	PlayerInput m_Input;
	InterfacePlay m_Interface;
	ScriptWorld m_Scripts;
	double m_StepSeconds = 0;
	double m_Left = 0;
	uint64_t m_StepCount = 0;
	uint64_t m_WorldStep = 0; // Without those in which the game stood still.
};

} // namespace Engine
