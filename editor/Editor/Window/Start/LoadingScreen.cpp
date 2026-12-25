#include "Editor/Window/Start/LoadingScreen.h"

namespace Engine::Editor::Ui
{

void LoadingScreen::Follow(const LoadProgress& progress)
{
	if (m_IsOver)
		return;
	if (m_Splash)
		m_Splash->Follow(progress);
	else if (!m_HasBegun)
		m_Splash = m_Open(progress);
	m_HasBegun = true;
	m_IsOver = progress.Step == LoadStep::Ready;
	m_Rounds = 0;
}

void LoadingScreen::Drop()
{
	m_Splash.reset();
	m_IsOver = true;
}

void LoadingScreen::KeepInFront()
{
	if (m_Splash)
		m_Splash->KeepInFront();
}

bool LoadingScreen::WaitForPicture()
{
	if (IsLoading() && ++m_Rounds > 1)
		Finish();
	else if (m_Splash && m_Splash->IsOver())
		m_Splash.reset();
	return IsLoading();
}

} // namespace Engine::Editor::Ui
