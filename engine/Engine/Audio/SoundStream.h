#pragma once
// The next second or so of a long sound, decoded ahead of what plays it. One thread reads what is there, which never
// waits; another one, or the same one in between, sees to it that there is always enough.
//
// Frames are counted on through every repetition: of a sound with 100 frames, frame 230 is its frame 30 the third time.
#include "Engine/Audio/Sound.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace Engine
{

class SoundDecoder;

class SoundStream
{
public:
	static constexpr uint64_t RingFrames = 1 << 16;

	SoundStream(std::shared_ptr<const Sound> sound, uint64_t from, bool loops);
	~SoundStream();

	// --- whoever plays it ---
	// All before this one are there, unless they were released. From `from` on.
	uint64_t End() const { return m_End.load(std::memory_order_acquire); }
	// Of frames that are there. Others are silence.
	void Read(int64_t from, size_t count, float* samples) const;
	void Release(uint64_t before) { m_Released.store(before, std::memory_order_release); } // Will not be read again.

	// --- whoever fills it, on any thread ---
	void SetLoops(bool loops) { m_Loops.store(loops, std::memory_order_relaxed); }
	// Until this many frames are there from the first one that was not released. All: as many as it has room for.
	void Fill(uint64_t ahead = RingFrames);
	bool WantsMore() const; // Whether a quarter of it is free.

private:
	void Decode(float* samples, uint64_t count); // Silence for what the file does not give.

	std::shared_ptr<const Sound> m_Sound;
	std::vector<float> m_Ring;
	uint64_t m_From = 0;
	std::atomic<uint64_t> m_End = 0;
	std::atomic<uint64_t> m_Released = 0;
	std::atomic<bool> m_Loops = false;

	std::mutex m_Filling; // Guards what follows.
	std::unique_ptr<SoundDecoder> m_Decoder;
	bool m_IsBroken = false; // Nothing comes any more until it begins again.
	bool m_IsTold = false;
};

} // namespace Engine
