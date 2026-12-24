#pragma once
// What a scene would sound like, for those who cannot hear it: it is played in a copy that nobody sees, all it plays is
// mixed in memory, and what comes out is measured.
#include "Engine/Audio/AudioMixer.h"
#include "Engine/Core/Json.h"
#include "Engine/Core/Result.h"

#include <deque>
#include <filesystem>
#include <string>
#include <vector>

namespace Engine::Editor
{

class Session;

struct SoundCheck
{
	double Seconds = 10;
	double Window = 0.5;        // Of each line of the levels.
	std::filesystem::path File; // Where to put what was heard, as a WAV file. Empty: nowhere.
};
Result<Json> CheckSound(Session& session, const SoundCheck& how);

// In decibels, with one digit behind the point: 0 is as loud as can be, -100 is silence.
double Decibels(float level);
// {"At", "Left", "Right", "Peak", "Groups", "TurnedDown"} for each `window` seconds. `groups`: their names.
Json DescribeLevels(
	const std::deque<LevelWindow>& levels, uint64_t from, double window, const std::vector<std::string>& groups);

} // namespace Engine::Editor
