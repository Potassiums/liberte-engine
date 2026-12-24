#include "Engine/Render/ScreenPace.h"

#include <algorithm>
#include <utility>

namespace Engine
{

constexpr double TooLate = 1.5, Rest = 6; // Pictures of the screen.
constexpr double MostLate = 3;            // So many in a row are no accident.
constexpr int MostPatience = 36'000;

void ScreenPace::Begin(double now)
{
	const double passed = (now - std::exchange(m_Last, now)) / m_Picture;
	if (passed > Rest) // Nothing was drawn for a while. If the next pictures are late, hardly anybody sees it.
	{
		m_Late = 0;
		if (m_Behind > 0 && m_Good >= m_Patience)
		{
			m_Behind--;
			m_Good = 0;
		}
		return;
	}
	if (passed < TooLate)
	{
		m_Late = std::max(m_Late - 0.25, 0.0);
		m_Good = std::min(m_Good + 1, MostPatience);
		return;
	}
	m_Late++;
	if (m_Late < MostLate || m_Behind == s_MostBehind)
		return;
	m_Behind++;
	m_Patience = m_Good < s_FirstPatience ? std::min(m_Patience * 2, MostPatience) : s_FirstPatience;
	m_Late = 0;
	m_Good = 0;
}

} // namespace Engine
