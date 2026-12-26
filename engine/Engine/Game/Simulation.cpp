#include "Engine/Game/Simulation.h"

#include <algorithm>
#include <cmath>

namespace Engine
{

Simulation::Simulation(std::unique_ptr<World> content, AssetDatabase& assets, const ProjectSettings& settings,
	std::vector<System> systems, ScriptOptions scripts)
	: m_Content(std::move(content)),
	  m_Assets(assets),
	  m_Prefabs(m_Content->Registry(), assets),
	  m_Physics(*m_Content, assets, settings.CollisionLayers),
	  m_Audio(*m_Content, assets, settings.Audio, settings.StepsPerSecond),
	  m_Systems(std::move(systems)),
	  m_Interface(*m_Content, assets, 1.0 / settings.StepsPerSecond),
	  m_Scripts({*m_Content, assets, m_Input, m_Interface, m_Physics, m_Audio, m_Prefabs},
		  1.0 / settings.StepsPerSecond, std::move(scripts)),
	  m_StepSeconds(1.0 / settings.StepsPerSecond)
{
	m_Content->ForgetLinks();
	m_Input.SetMap(settings.Input);
}

void Simulation::Push(const InputEvent& event)
{
	if (m_Interface.Push(event))
		return;
	if (const auto held = m_HeldBefore.find(event.Control); held != m_HeldBefore.end())
		held->second = event.Value;
	else
		m_Input.Push(event);
}

void Simulation::Step()
{
	const bool wasPaused = m_Interface.IsPaused();
	m_Interface.Step();
	const bool isPaused = m_Interface.IsPaused();
	// That a key was let go meanwhile is told when the game goes on: nobody would hear of it before, and a script that
	// waits for it would wait forever.
	if (wasPaused && !isPaused)
		for (const auto& [control, value] : std::exchange(m_HeldBefore, {}))
			m_Input.Push({control, value});
	m_Input.Step();
	if (isPaused && !wasPaused)
		for (size_t i = 0; i < static_cast<size_t>(InputControl::MouseX); i++)
			if (const auto control = static_cast<InputControl>(i); std::abs(m_Input.ValueOf(control)) >= 0.5f)
				m_HeldBefore[control] = m_Input.ValueOf(control);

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
