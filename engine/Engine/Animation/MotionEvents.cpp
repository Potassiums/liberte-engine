#include "Engine/Animation/MotionEvents.h"

#include <algorithm>

namespace Engine
{

static constexpr size_t s_MostEvents = 32; // That are remembered.

void TellEvents(Animator& animator, const std::string& motion, const Animation& clip, float from, float to, bool loops,
	uint64_t step)
{
	if (clip.Events.empty() || !(to > from) || clip.Seconds <= 0)
		return;
	const int rounds = loops ? std::min(static_cast<int>(std::min(to, 1e6f)), 100) : 0;
	for (int round = 0; round <= rounds; round++)
		for (const AnimationEvent& event : clip.Events)
		{
			const float at = static_cast<float>(round) + event.Seconds / clip.Seconds;
			if ((at >= from && at < to) || (!loops && at == 1 && to == 1))
				animator.Events.push_back({event.Name, motion, step});
		}
	const auto isOld = [&](const MotionEvent& event) { return event.Step != step; };
	while (animator.Events.size() > s_MostEvents && isOld(animator.Events.front()))
		animator.Events.erase(animator.Events.begin());
}

} // namespace Engine
