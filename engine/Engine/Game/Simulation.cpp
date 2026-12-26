#include "Engine/Game/Simulation.h"

#include <algorithm>
#include <cmath>

namespace Engine
{

Simulation::Simulation(std::unique_ptr<World> content, AssetDatabase& assets, const ProjectSettings& settings,
	std::vector<System> systems, ScriptOptions scripts, std::filesystem::path inputPreferences)
	: m_Content(std::move(content)),
	  m_Assets(assets),
	  m_Prefabs(m_Content->Registry(), assets),
	  m_Physics(*m_Content, assets, settings.CollisionLayers),
	  m_Audio(*m_Content, assets, settings.Audio, settings.StepsPerSecond),
	  m_Systems(std::move(systems)),
	  m_Input(settings.Input, std::move(inputPreferences)),
	  m_Interface(*m_Content, assets, 1.0 / settings.StepsPerSecond),
	  m_Scripts({*m_Content, assets, m_Input, m_Interface, m_Physics, m_Audio, m_Prefabs},
		  1.0 / settings.StepsPerSecond, std::move(scripts)),
	  m_StepSeconds(1.0 / settings.StepsPerSecond)
{
	m_Content->ForgetLinks();
}

void Simulation::SetGamepads(std::span<const GamepadInfo> pads)
{
	std::vector<int> removed;
	for (const auto& device : m_Input.Devices())
		if (device.Id >= FirstGamepadId)
		{
			auto now = std::ranges::find(pads, device.Id, &GamepadInfo::Id);
			if (now == pads.end() || now->Guid != device.Guid)
				removed.push_back(device.Id);
		}
	for (int id : removed)
	{
		m_Interface.ReleaseDevice(id);
		m_Input.Disconnect(id);
	}
	for (const auto& pad : pads)
		m_Input.Connect(pad);
}

void Simulation::ReleaseInput()
{
	for (const auto& device : m_Input.Devices())
		m_Interface.ReleaseDevice(device.Id);
	m_Input.ReleaseAll();
}

void Simulation::Push(const InputEvent& input)
{
	InputEvent event = input;
	if (!m_Input.Capture(event) && !m_Interface.Push(event))
		m_Input.Deliver(event);
}

void Simulation::Step()
{
	const bool wasPaused = m_Interface.IsPaused();
	m_Interface.Step();
	const bool isPaused = m_Interface.IsPaused();
	// That a key was let go meanwhile is told when the game goes on: nobody would hear of it before, and a script that
	// waits for it would wait forever.
	m_Input.Step(m_StepSeconds, isPaused);
	if (isPaused && !wasPaused)
		m_Input.Pause();

	m_StepCount++;
	if (!isPaused)
		m_WorldStep++;
	StepContext context{*m_Content, m_Assets, m_Input, m_Interface, m_Physics, m_Audio, m_Scripts,
		static_cast<float>(m_StepSeconds), m_WorldStep};
	for (const System& system : m_Systems)
		if (!isPaused || system.GoesOnInPause)
			system.Run(context);
}

void Simulation::Advance(double seconds)
{
	m_Left += std::min(seconds, s_MostSecondsAtOnce);
	while (m_Left >= m_StepSeconds && !WantsToQuit())
	{
		m_Left -= m_StepSeconds;
		Step();
	}
}

} // namespace Engine
