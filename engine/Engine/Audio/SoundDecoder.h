#pragma once
// Makes numbers out of a WAV, FLAC or MP3 file, a part at a time.
#include "Engine/Audio/Sound.h"
#include "Engine/Core/Result.h"

#include <memory>
#include <span>

namespace Engine
{

class SoundDecoder
{
public:
	// `findsPlaces`: Seek is quick in every file. For that an MP3 file has to be looked through once.
	static Result<std::unique_ptr<SoundDecoder>> Open(const SoundPlace& place, bool findsPlaces = false);
	~SoundDecoder();
	SoundDecoder(const SoundDecoder&) = delete;
	SoundDecoder& operator=(const SoundDecoder&) = delete;

	int Rate() const;
	int Channels() const; // 1 or 2; files with more are mixed together into 2.
	// How long the file says it is; 0 if it does not say. One that was cut off or damaged ends earlier.
	uint64_t Frames();
	// Fills `samples`, one number for each channel of each frame, and returns how many frames there were. Fewer than
	// asked for: the sound is over.
	size_t Read(std::span<float> samples);
	bool Seek(uint64_t frame);

private:
	SoundDecoder();

	struct Parts;
	std::unique_ptr<Parts> m_Parts;
};

} // namespace Engine
