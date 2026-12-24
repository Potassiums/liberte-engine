#pragma once
// Sounds that a game's code plays by itself: a shot, a step, the click of a button. What an entity always has with it,
// like the humming of a machine or the music of a level, is a SoundSource (Engine/Audio/AudioComponents.h).
//
// All answers are by the game's own time, not by what the speakers have come to, so the same game stays the same
// whether anybody hears it or not.
#include "Engine/Audio/AudioComponents.h"
#include "Engine/Math/Math.h"

#include <cstdint>
#include <optional>
#include <string_view>

namespace Engine
{

// One sound that was begun. It stays good, and names nothing any more once that is over.
struct SoundHandle
{
	uint64_t Number = 0; // 0: none.

	explicit operator bool() const { return Number != 0; }
	bool operator==(const SoundHandle&) const = default;
};

struct SoundPlay // How it is played: as in a SoundSource.
{
	AssetId Sound;
	std::optional<vec3> At = {}; // In the world. Without it, it is the same everywhere.
	std::string_view Group = "Effects";
	float Volume = 1;
	float Pitch = 1;
	bool Loops = false;
	float Near = 1;
	float Far = 30;
	SoundFalloff Falloff = SoundFalloff::Natural;
	float FadeSeconds = 0; // How long it takes to come.
	float Start = 0;       // How far into it, in seconds.
	int Priority = 0;
};

class AudioAccess
{
public:
	virtual ~AudioAccess() = default;

	// Begins with this step. No handle: the sound cannot be read, and the log says why.
	virtual SoundHandle Play(const SoundPlay& how) = 0;
	// Reads it now, so that it need not be read in the middle of the game when it is played first.
	virtual void Prepare(AssetId sound) = 0;

	// Whether it is not over yet. Also true for one that is not heard at the moment, because it is too far away or
	// there are too many.
	virtual bool IsPlaying(SoundHandle sound) const = 0;
	virtual float SecondsOf(SoundHandle sound) const = 0; // How far into it; 0 when it is over.
	// These do nothing with one that is over.
	virtual void Stop(SoundHandle sound, float fadeSeconds = 0) = 0; // Never with a click.
	virtual void SetVolume(SoundHandle sound, float volume, float fadeSeconds = 0) = 0;
	virtual void SetPitch(SoundHandle sound, float pitch) = 0;
	virtual void Move(SoundHandle sound, const vec3& to) = 0; // One that has a place.

	// Of one of the project's Audio.Groups, or of "Master": everything. For as long as the game is played; what it
	// begins with is the project's.
	virtual void SetGroupVolume(std::string_view group, float volume, float fadeSeconds = 0) = 0;
	virtual float GroupVolume(std::string_view group) const = 0; // As it is now, also while it fades.
};

} // namespace Engine
