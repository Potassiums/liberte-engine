#include "Engine/Audio/Speakers.h"

#include "Engine/Core/Log.h"

#include <algorithm>
#include <chrono>

namespace Engine
{

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

static constexpr auto s_Rhythm = 10ms;      // Of reading ahead.
static constexpr auto s_CloseAfter = 5s;    // Without a sound.
static constexpr auto s_TryAgain = 3s;      // After it did not work.
static constexpr auto s_GoneAfter = 1500ms; // Without a sign of life.

Speakers::Speakers(AudioDeviceKind kind)
	: m_Kind(kind),
	  m_Thread([this](std::stop_token stop) { Run(std::move(stop)); })
{
}

Speakers::~Speakers()
{
	std::vector<std::shared_ptr<AudioMixer>> mixers;
	{
		const std::scoped_lock lock(m_List);
		mixers = m_Mixers;
	}
	for (const std::shared_ptr<AudioMixer>& mixer : mixers)
		Stop(mixer);
	m_Thread.request_stop();
	m_Wake.notify_all();
	m_Thread.join();
}

void Speakers::Play(std::shared_ptr<AudioMixer> mixer)
{
	{
		const std::scoped_lock lock(m_List);
		std::erase(m_Leaving, mixer);
		if (std::ranges::find(m_Mixers, mixer) != m_Mixers.end())
			return;
		mixer->SetLive(m_IsRunning);
		m_Mixers.push_back(std::move(mixer));
	}
	Update();
}

void Speakers::Stop(const std::shared_ptr<AudioMixer>& mixer)
{
	const std::scoped_lock lock(m_List);
	if (std::erase(m_Mixers, mixer) == 0)
		return;
	mixer->SetHeld(true);
	mixer->SetLive(false);
	if (mixer->HasTail())
		m_Leaving.push_back(mixer);
}

void Speakers::Update()
{
	if (!HasSomethingToPlay())
		return;
	{
		const std::scoped_lock lock(m_Sleeping);
		m_IsWoken = true;
	}
	m_Wake.notify_all();
}

bool Speakers::HasSomethingToPlay()
{
	const std::scoped_lock lock(m_List);
	return !m_Leaving.empty() || std::ranges::any_of(m_Mixers,
									 [](const std::shared_ptr<AudioMixer>& mixer) { return mixer->WantsToBeHeard(); });
}

Speakers::State Speakers::GetState() const
{
	const std::scoped_lock lock(m_StateMutex);
	return m_State;
}

void Speakers::Report(State state)
{
	const std::scoped_lock lock(m_StateMutex);
	if (!state.Problem.empty() && state.Problem != m_State.Problem)
		Log::Warning("Sound", "{}", state.Problem);
	m_State = std::move(state);
}

void Speakers::SetLive(bool isLive)
{
	const std::scoped_lock lock(m_List);
	m_IsRunning = isLive;
	for (const std::shared_ptr<AudioMixer>& mixer : m_Mixers)
		mixer->SetLive(isLive);
	if (!isLive)
		m_Leaving.clear();
}

// On the system's thread.
void Speakers::Fill(std::span<float> stereo)
{
	const std::scoped_lock lock(m_List);
	for (const std::shared_ptr<AudioMixer>& mixer : m_Mixers)
		mixer->AddTo(stereo);
	for (const std::shared_ptr<AudioMixer>& mixer : m_Leaving)
		mixer->AddTo(stereo);
	for (float& sample : stereo) // Each is not too loud by itself, but both together could be.
		sample = std::clamp(sample, -1.0f, 1.0f);
}

void Speakers::Run(std::stop_token stop)
{
	std::unique_ptr<AudioDevice> device;
	Clock::time_point lastSound = Clock::now(), lastSign = lastSound, nextTry = lastSound;
	uint64_t calls = 0;
	const auto close = [&]
	{
		SetLive(false);
		device.reset();
	};
	while (true)
	{
		const Clock::time_point now = Clock::now();
		const bool isWanted = HasSomethingToPlay();
		if (isWanted)
			lastSound = now;
		if (stop.stop_requested() && (!isWanted || !device || now - lastSign > 200ms))
			break;
		if (!device && isWanted && now >= nextTry)
		{
			Result<std::unique_ptr<AudioDevice>> opened =
				AudioDevice::Open(m_Kind, [this](std::span<float> stereo) { Fill(stereo); });
			if (opened)
			{
				device = opened.Take();
				calls = 0;
				lastSign = lastSound = Clock::now();
				SetLive(true);
				Report({true, device->Name(), {}});
			}
			else
			{
				nextTry = Clock::now() + s_TryAgain;
				Report({false, {}, opened.GetError().Message});
			}
		}
		if (device)
		{
			std::vector<std::shared_ptr<AudioMixer>> mixers;
			std::vector<std::shared_ptr<AudioMixer>> gone; // Let go of here, and not where the sound is made.
			{
				const std::scoped_lock lock(m_List);
				mixers = m_Mixers;
				for (const std::shared_ptr<AudioMixer>& mixer : m_Leaving)
					if (!mixer->HasTail())
						gone.push_back(mixer);
				std::erase_if(m_Leaving, [](const std::shared_ptr<AudioMixer>& mixer) { return !mixer->HasTail(); });
			}
			for (const std::shared_ptr<AudioMixer>& mixer : mixers)
				mixer->FillStreams();
			if (device->Calls() != calls)
			{
				calls = device->Calls();
				lastSign = now;
			}
			else if (now - lastSign > s_GoneAfter)
			{
				close();
				nextTry = Clock::now() + s_TryAgain;
				Report({false, {}, "The speakers do not play any more"});
			}
			if (device && now - lastSound > s_CloseAfter)
			{
				close();
				Report({});
			}
		}
		std::unique_lock lock(m_Sleeping);
		if (stop.stop_requested()) // Only the last few hundredths of a second are still played.
			m_Wake.wait_for(lock, 1ms);
		else if (device)
			m_Wake.wait_for(lock, stop, s_Rhythm, [] { return false; });
		else
			m_Wake.wait(lock, stop, [this] { return m_IsWoken; });
		m_IsWoken = false;
	}
	close();
	Report({});
}

} // namespace Engine
