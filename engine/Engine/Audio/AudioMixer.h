#pragma once
// Adds up all sounds of a game into left and right. It knows nothing of places, distances and entities: AudioWorld
// tells it how loud each sound is on each side. What it makes is measured, and heard if there are Speakers.
//
// It is moved on either by the steps of the game, as in every test, or by the speakers, which need the next sound
// exactly when they need it. In both cases it makes the same out of the same.
#include "Engine/Audio/Sound.h"
#include "Engine/Math/Math.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <span>
#include <vector>

namespace Engine
{

class SoundStream;

// How loud something was during one LevelWindow. By 1, which is as loud as a file can be.
struct SoundLevel
{
	vec2 Peak{0.0f};   // Left and right.
	vec2 Square{0.0f}; // The mean of the squares. Its root is what comes closest to how loud it seems.
};

struct LevelWindow
{
	static constexpr uint32_t Frames = 2400; // 0.05 s.
	static constexpr size_t MostGroups = 32;

	uint64_t Number = 0; // From 0, counted on from when the mixer was made.
	SoundLevel All;      // What is heard.
	std::array<SoundLevel, MostGroups> Groups;
	float Limit = 1; // To how much of itself it had to be turned down at most, so as not to be too loud.
};

enum class MixerAct : uint8_t
{
	Start,
	Set,
	Stop, // It goes into silence.
};

struct MixerChange
{
	MixerAct Act = MixerAct::Start;
	uint64_t Number = 0; // Of the sound; it is chosen by whoever starts it.
	// Until the Gain is reached, or silence when it stops. 0: at once.
	uint32_t Frames = 0;
	// What the left and the right of the sound become: left to left, right to left, left to right, right to right. The
	// only channel of a sound that has one is the left.
	vec4 Gain{1, 0, 0, 1};
	double Step = 1; // How many of its frames are played in one frame of the mixer.
	bool Loops = false;
	// --- only to start it ---
	std::shared_ptr<const Sound> What = {};
	double From = 0;                // The frame where it begins.
	int Group = -1;                 // Where it is measured. -1: in none.
	bool ComesOutOfSilence = false; // And takes Frames to reach its Gain.
};

class AudioMixer
{
public:
	static constexpr int Rate = 48000;
	// By how many frames everything comes later, so that it can be turned down before it is too loud.
	static constexpr uint32_t Latency = 128;
	static constexpr uint32_t FadeFrames = 480; // 10 ms: as short as can be without a click.

	AudioMixer();
	~AudioMixer();
	AudioMixer(const AudioMixer&) = delete;
	AudioMixer& operator=(const AudioMixer&) = delete;

	// --- the game, on its thread ---
	// They take effect together with the next frames that are mixed.
	void Submit(std::vector<MixerChange> changes);
	// Mixes this many frames and measures them. Does nothing while the speakers do the mixing. `heard`: they are added
	// to it, left and right in turn.
	void Advance(uint32_t frames, std::vector<float>* heard = nullptr);
	// The last minute, the oldest first. Good until the next call.
	const std::deque<LevelWindow>& Levels();
	bool IsSounding() const { return m_IsSounding.load(std::memory_order_relaxed); } // Whether it has any sounds.
	// And is not held, or fades out just now.
	bool WantsToBeHeard() const { return (IsSounding() && !m_IsHeld.load(std::memory_order_relaxed)) || HasTail(); }

	// Held, nothing is heard of it and only Advance moves it on. It goes and comes back without a click.
	void SetHeld(bool isHeld);
	// How loud it comes out of the speakers. It is measured as if this were 1.
	void SetOutput(float volume) { m_Output.store(volume, std::memory_order_relaxed); }

	// --- the speakers, on theirs ---
	void SetLive(bool isLive); // Whether they do the mixing. Not while it is held.
	void AddTo(std::span<float> stereo);
	void FillStreams();
	bool HasTail() const { return m_HasTail.load(std::memory_order_relaxed); } // Something to be heard even if held.

private:
	static constexpr uint32_t s_Block = 32;     // Volumes change by lines that are as long.
	static constexpr uint32_t s_Ahead = 4;      // Blocks. Latency.
	static constexpr size_t s_LongestTaps = 64; // To each side of a frame.

	struct Voice
	{
		uint64_t Number = 0;
		std::shared_ptr<const Sound> What;
		std::shared_ptr<SoundStream> Stream;
		int64_t Frame = 0;     // Counted on through all repetitions, as in SoundStream.
		uint64_t Fraction = 0; // Of it, in 32 bits.
		uint64_t Step = 0;     // With as many bits behind the point.
		int64_t End = 0;
		int Group = -1;
		vec4 Gain{0.0f};
		vec4 GainTo{0.0f};
		uint32_t GainBlocks = 0;
		float Fade = 1;
		float FadeTo = 1;
		uint32_t FadeBlocks = 0;
		bool IsOver = false;
	};
	struct Bus
	{
		std::array<float, 2 * s_Block> Samples;
	};
	// Everything that moves on while it is mixed. It can be copied and put back.
	struct State
	{
		std::vector<Voice> Voices;
		std::array<Bus, s_Ahead + 1> Coming{}; // The oldest first.
		std::array<float, s_Ahead + 1> Needed; // To what each has to be turned down.
		float Limit = 1;
		Bus Ready{};
		uint32_t ReadyFrom = s_Block;
	};
	struct ChangeToMake
	{
		MixerChange Change;
		std::shared_ptr<SoundStream> Stream;
	};
	struct Pending // What goes from one thread to the other.
	{
		std::vector<ChangeToMake> Changes;
		std::vector<Voice> Over;
		std::vector<LevelWindow> Levels;
	};

	void Pass(bool mayWait);
	void Apply(ChangeToMake& made);
	void Collect();
	void Mix(float* stereo, uint32_t frames, bool mayRead); // Without a target: it is only measured.
	void MixBlock(bool mayRead);
	void MixVoice(Voice& voice, bool mayRead);
	bool Fetch(Voice& voice, int64_t from, size_t count, bool mayRead, const float*& samples);
	void LimitBlock();
	void Measure(const Bus& all);

	std::mutex m_Mixing; // Guards the state and all that belongs to it.
	State m_State;
	std::array<Bus, 1 + LevelWindow::MostGroups> m_Buses;
	uint64_t m_UsedBuses = 0;
	std::vector<float> m_Scratch;
	std::vector<ChangeToMake> m_Taken;
	std::vector<Voice> m_Over;
	std::vector<LevelWindow> m_NewLevels;
	LevelWindow m_Window;
	uint32_t m_WindowFrames = 0;
	std::atomic<bool> m_IsHeld = false;
	bool m_IsLive = false;
	bool m_IsTrying = false; // What is mixed will be mixed again.
	std::vector<float> m_Tail;
	size_t m_TailFrom = 0;
	float m_Out = 0; // How loud it comes out at the moment.

	std::mutex m_Passing; // Guards m_Pending; never held for long.
	Pending m_Pending;
	std::mutex m_StreamList;
	std::vector<std::weak_ptr<SoundStream>> m_Streams;

	std::atomic<float> m_Output = 1;
	std::atomic<bool> m_IsSounding = false;
	std::atomic<bool> m_HasTail = false;
	std::deque<LevelWindow> m_Levels; // Only the game's thread knows these.
};

} // namespace Engine
