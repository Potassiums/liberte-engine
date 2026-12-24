#pragma once
// The tools that make shapes, and below them the settings of the one that is in use.
#include "Editor/Window/Modelling/Modeller.h"
#include "Editor/Window/Panel.h"

namespace Engine::Editor::Ui
{

class ModellingPanel final : public Panel
{
public:
	void Draw(Workspace& workspace) override;

private:
	void DrawTools(Modeller& tools, float room);

	SettingRows m_Rows;
	bool m_AreToolsOpen = true;
	ToolId m_Pointed = ToolId::None; // The last time. Where there is no room for names, the heading has this one's.
	ToolId m_Shown = ToolId::None;   // Whose settings.
};

} // namespace Engine::Editor::Ui
