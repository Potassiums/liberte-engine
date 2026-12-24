#pragma once
// How many pictures may lie ready in front of the screen. Each one makes what is seen older by one picture of the
// screen; with too few of them the screen shows some pictures twice. Which number is right depends on the system, on
// the graphics card and on how long a picture takes, so it is found by trying.
#include <cstdint>

namespace Engine
{

class ScreenPace
{
public:
	static constexpr uint64_t s_MostBehind = 2;

	explicit ScreenPace(double picture = 1.0 / 60) // How long the screen shows one, in seconds.
		: m_Picture(picture)
	{
	}

	// How many of the last pictures need not have been seen yet when the next one is begun.
	uint64_t Behind() const { return m_Behind; }
	// A picture is begun, at this time in seconds.
	void Begin(double now);

private:
	static constexpr int s_FirstPatience = 600; // Pictures until fewer are tried again: ten seconds, mostly.

	double m_Picture, m_Last = 0;
	double m_Late = 0; // Goes up with every picture that took too long, and down with the others.
	uint64_t m_Behind = 0;
	int m_Good = 0; // Pictures since the last change that came in time.
	int m_Patience = s_FirstPatience;
};

} // namespace Engine
