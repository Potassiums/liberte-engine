#pragma once
// How the splash screen moves on while the editor loads. Loading goes in jumps, says nothing for as long as the
// graphics card takes to start, and may be over before anybody has seen a thing: this makes something of it that can be
// looked at.
#include "Editor/LoadProgress.h"
#include "Editor/Window/Start/SplashPicture.h"

#include <array>
#include <optional>

namespace Engine::Editor::Ui
{

// Where the splash screen's window is, and how much of it can be seen.
struct SplashPlace
{
	float Down = 0; // Points, from where it came up. Less than 0: above that.
	float Opacity = 1;

	bool operator==(const SplashPlace&) const = default;
};

// The lines grow as fast as the editor loads, but never so fast that nobody could follow them. Then the eye lights up,
// and the window takes a small swing upward and falls away.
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
	void Skip();                      // Somebody has seen enough: it falls as soon as everything is there.
	SplashMoment Move(float seconds); // What is seen so much later than last time.
	SplashPlace Place() const;        // The same.
	bool IsLeaving() const { return m_Leaving > 0; }
	bool IsOver() const; // Everything is there, and it has fallen.

private:
	float Goal() const;
	void Grow(float seconds);
	SplashMoment Describe() const;

	LoadProgress m_Progress;
	std::array<std::optional<LoadProgress>, size_t(LoadStep::Ready) + 1> m_Heard; // The last of each step.
	bool m_IsStill;
	bool m_HasBegun = false;
	bool m_IsSkipped = false;
	float m_Share = 0;
	// Seconds.
	float m_InStep = 0;
	float m_Lit = 0;
	float m_Leaving = 0;
};

} // namespace Engine::Editor::Ui
