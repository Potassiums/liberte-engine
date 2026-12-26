#include "Engine/Game/Simulation.h"

#include <algorithm>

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

void Simulation::Step()
{
	m_Input.Step();
	m_Interface.Step();
	StepContext context{*m_Content, m_Assets, m_Input, m_Interface, m_Physics, m_Audio, m_Scripts,
		static_cast<float>(m_StepSeconds), ++m_StepCount};
	for (const System& system : m_Systems)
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
