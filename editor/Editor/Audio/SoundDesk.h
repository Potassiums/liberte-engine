#pragma once
// What is heard of the editor: the game that is played, and a sound that somebody listens to.
//
// An editor is silent until it is told that it may be heard. The one with a window on the screen is; one without, or
// with a window that nobody sees, only when it was started with --sound. It is tested and driven by programs, and
// whoever sits at the computer should not hear what they do.
#include "Engine/Assets/Asset.h"
#include "Engine/Audio/Speakers.h"
#include "Engine/Core/Result.h"
#include "Engine/Game/Simulation.h"

#include <chrono>
#include <optional>

namespace Engine::Editor
{

class SoundDesk
{
public:
	explicit SoundDesk(AssetView& assets);
	~SoundDesk();

	void MayBeHeard(AudioDeviceKind kind = AudioDeviceKind::Speakers);
	bool IsAllowed() const { return m_Speakers != nullptr; }
	Speakers::State GetState() const { return m_Speakers ? m_Speakers->GetState() : Speakers::State(); }

	// To be called when a game begins, ends, is paused or goes on, and in every picture. Null: none is played.
	void Follow(const Simulation* game, bool isPaused, bool isMuted);

	// Plays a sound as its file is, in place of the one that is listened to already.
	struct How
	{
		float Volume = 1;
		float Pitch = 1;
		bool Loops = false;
		float Start = 0; // Seconds.
	};
	Result<void> Listen(AssetId sound, const How& how);
	Result<void> Listen(AssetId sound) { return Listen(sound, How()); }
	void StopListening();
	struct Listening
	{
		AssetId Sound;
		float Seconds = 0; // How far into it.
		float Length = 0;
		bool Loops = false;
	};
	std::optional<Listening> NowListening() const;

private:
	using Clock = std::chrono::steady_clock;

	AssetView& m_Assets;
	std::shared_ptr<AudioMixer> m_Game;
	std::shared_ptr<AudioMixer> m_Single = std::make_shared<AudioMixer>();
	uint64_t m_LastNumber = 0;
	AssetId m_Sound; // Null: none.
	How m_How;
	double m_Length = 0;
	Clock::time_point m_Begun;
	std::unique_ptr<Speakers> m_Speakers; // The last, so that it lets go of the others first.
};

} // namespace Engine::Editor
