#include "Editor/Audio/SoundDesk.h"

#include "Engine/Audio/AudioWorld.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor
{

SoundDesk::SoundDesk(AssetView& assets)
	: m_Assets(assets)
{
}

SoundDesk::~SoundDesk() = default;

void SoundDesk::MayBeHeard(AudioDeviceKind kind)
{
	m_Speakers = std::make_unique<Speakers>(kind);
	m_Speakers->Play(m_Single);
	if (m_Game)
		m_Speakers->Play(m_Game);
}

void SoundDesk::Follow(const Simulation* game, bool isPaused, bool isMuted)
{
	const std::shared_ptr<AudioMixer> mixer = game ? game->Audio().Mixer() : nullptr;
	if (mixer != m_Game)
	{
		if (m_Game && m_Speakers)
			m_Speakers->Stop(m_Game);
		m_Game = mixer;
		if (m_Game)
		{
			m_Game->SetHeld(isPaused);
			if (m_Speakers)
				m_Speakers->Play(m_Game);
		}
	}
	if (m_Game)
	{
		m_Game->SetHeld(isPaused);
		m_Game->SetOutput(isMuted ? 0.0f : 1.0f);
	}
	if (m_Speakers)
		m_Speakers->Update();
}

Result<void> SoundDesk::Listen(AssetId sound, const How& how)
{
	if (!m_Speakers)
		return Error{
			"this editor was started without a window that is seen, so it is silent. With --sound it plays aloud. "
			"Sound.Check says what the scene sounds like, and Asset.Read how loud a sound is"};
	Result<std::shared_ptr<const Sound>> loaded = m_Assets.Load<Sound>(sound);
	if (!loaded)
		return loaded.GetError();
	const std::shared_ptr<const Sound> what = loaded.Take();
	const double start = how.Loops ? std::fmod(how.Start, what->Seconds()) : static_cast<double>(how.Start);
	if (start >= what->Seconds())
		return Error{
			std::format("it is over after {:.3g} s, so it cannot begin at {:.3g} s", what->Seconds(), how.Start)};

	StopListening();
	m_Sound = sound;
	m_How = how;
	m_Length = what->Seconds();
	m_Begun =
		Clock::now() - std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(start / how.Pitch));
	const float volume = how.Volume;
	std::vector<MixerChange> changes;
	changes.push_back({.Number = ++m_LastNumber,
		.Frames = AudioMixer::FadeFrames / 2,
		.Gain = what->Channels == 2 ? vec4(volume, 0, 0, volume) : vec4(volume, 0, volume, 0),
		.Step = static_cast<double>(what->Rate) / AudioMixer::Rate * how.Pitch,
		.Loops = how.Loops,
		.What = what,
		.From = std::floor(start * what->Rate),
		.ComesOutOfSilence = start > 0});
	m_Single->Submit(std::move(changes));
	m_Speakers->Update();
	return {};
}

void SoundDesk::StopListening()
{
	if (NowListening())
	{
		std::vector<MixerChange> changes;
		changes.push_back({.Act = MixerAct::Stop, .Number = m_LastNumber, .Frames = AudioMixer::FadeFrames});
		m_Single->Submit(std::move(changes));
	}
	m_Sound = {};
}

std::optional<SoundDesk::Listening> SoundDesk::NowListening() const
{
	if (!m_Sound)
		return std::nullopt;
	double seconds = std::chrono::duration<double>(Clock::now() - m_Begun).count() * m_How.Pitch;
	if (seconds >= m_Length)
	{
		if (!m_How.Loops)
			return std::nullopt;
		seconds = std::fmod(seconds, m_Length);
	}
	return Listening{m_Sound, static_cast<float>(seconds), static_cast<float>(m_Length), m_How.Loops};
}

} // namespace Engine::Editor
