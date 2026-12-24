#pragma once
// Light and weather of the whole scene in one place, whichever entities they belong to: the atmosphere or the plain
// sky, the sun, and what is done to the finished picture.
#include "Editor/Window/ComponentSections.h"
#include "Editor/Window/Panel.h"

namespace Engine::Editor::Ui
{

class LightingPanel final : public Panel
{
public:
	void Draw(Workspace& workspace) override;

private:
	ComponentSections m_Sections;
	PropertyRows::Filter m_Filter;
};

} // namespace Engine::Editor::Ui
