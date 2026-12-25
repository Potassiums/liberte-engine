#pragma once
// How the splash screen moves on while the editor loads. Loading goes in jumps, and says nothing for as long as the
// graphics card takes to start: this makes something of it that can be looked at.
#include "Editor/LoadProgress.h"
#include "Editor/Window/Start/SplashPicture.h"

namespace Engine::Editor::Ui
{

// Goes as fast as the editor loads. Then it stays for half a second, in which the last lines are drawn and the eye
// lights up, and falls apart from the right to the left.
class SplashMotion
{
public:
	// `isStill`: for somebody who wants no motion on the screen. It then changes only when something has been done, and
	// is over at once.
	explicit SplashMotion(bool isStill = false)
		: m_IsStill(isStill)
	{
	}

	// Begins where the first step it hears of begins: a project opened later has no graphics card to start.
	void Follow(LoadProgress progress);
	SplashMoment Move(float seconds); // What is seen so much later than last time.
	bool IsOver() const;              // Everything is there, and nothing of it is left.

private:
	float Goal() const;

	LoadProgress m_Progress;
	bool m_IsStill;
	bool m_HasBegun = false;
	float m_Share = 0;
	float m_InStep = 0;    // Seconds.
	float m_ReadyFrom = 0; // How far it had come when everything was there.
};

} // namespace Engine::Editor::Ui
