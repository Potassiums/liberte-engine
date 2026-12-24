#pragma once
// Lets mixers be heard: that of a game, and in the editor also that of a sound that somebody listens to.
//
// Nothing in the engine makes one of these by itself. An exported game does, and the editor when it shows its window,
// so whatever runs without one is silent. Even then the speakers are only open while there is something to be heard:
// open ones keep the computer from going to sleep.
#include "Engine/Audio/AudioDevice.h"
#include "Engine/Audio/AudioMixer.h"

#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace Engine
{

class Speakers
{
public:
	explicit Speakers(AudioDeviceKind kind = AudioDeviceKind::Speakers);
	~Speakers();

	void Play(std::shared_ptr<AudioMixer> mixer); // Until Stop.
	void Stop(const std::shared_ptr<AudioMixer>& mixer);
	// To be called when something may have begun to sound, in every picture or step. Never waits for anything.
	void Update();

	struct State
	{
		bool IsOpen = false;
		std::string Device;  // What it plays with.
		std::string Problem; // Why it does not, if it should.
	};
	State GetState() const;

private:
	void Run(std::stop_token stop);
	void Fill(std::span<float> stereo);
	bool HasSomethingToPlay();
	void SetLive(bool isLive);
	void Report(State state);

	AudioDeviceKind m_Kind;
	std::mutex m_List;
	std::vector<std::shared_ptr<AudioMixer>> m_Mixers;
	std::vector<std::shared_ptr<AudioMixer>> m_Leaving; // Stopped, and still to be faded out.
	bool m_IsRunning = false;                           // The device is there and asks for sound.
	mutable std::mutex m_StateMutex;
	State m_State;
	std::mutex m_Sleeping;
	std::condition_variable_any m_Wake;
	bool m_IsWoken = false;
	std::jthread m_Thread; // Opens and closes the device, which takes its time, and reads streamed sounds.
};

} // namespace Engine
