#include "Engine/Audio/AudioWorld.h"

#include "Engine/Core/Log.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Components.h"
#include "Engine/Render/RenderScene.h"
#include "Engine/World/Transform.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>

namespace Engine
{

// Softer than this (-80 dB) nothing is mixed.
static constexpr float s_Inaudible = 0.0001f;
// Those that are heard already are this much more important, so that two that are as loud do not take turns.
static constexpr float s_Staying = 1.25f;
// A fade that is shorter would be a click, and ending does not click by itself.
static constexpr float s_ShortestFade = 0.01f;

static float Clean(float value, float least, float most, float otherwise) // A game can set anything.
{
	return std::isfinite(value) ? std::clamp(value, least, most) : otherwise;
}

static float CleanVolume(float volume)
{
	return Clean(volume, 0, 100, 0);
}

static float CleanPitch(float pitch)
{
	return Clean(pitch, 0.05f, 16, 1);
}

void AudioWorld::Ramp::Go(float to, float seconds)
{
	To = to;
	Left = seconds >= s_ShortestFade ? seconds : 0;
	if (Left == 0)
		Value = to;
}

void AudioWorld::Ramp::Step(double seconds)
{
	if (Left <= seconds * 1.0001)
	{
		Left = 0;
		Value = To;
		return;
	}
	Value += (To - Value) * static_cast<float>(seconds / Left);
	Left -= seconds;
}

Ears FindEars(const World& world, bool* areSeveral)
{
	Ears ears;
	size_t count = 0;
	world.Each<SoundListener>(
		[&](Entity entity, const SoundListener&)
		{
			ears.At = entity;
			++count;
		});
	if (areSeveral)
		*areSeveral = count > 1;
	if (count > 1)
		for (const World::OutlineEntry& entry : world.Outline())
			if (world.Has<SoundListener>(entry.At))
			{
				ears.At = entry.At;
				break;
			}

	const Entity camera = FindCamera(world);
	if (ears.At == Entity::None)
		ears.At = camera;
	const FoundRules rules = FindRules(world);
	ears.IsFlat = rules.Rules.IsFlat;
	if (rules.At == Entity::None && camera != Entity::None &&
		world.TryGet<Camera>(camera)->Kind == Projection::Orthographic)
	{
		// Nothing says so, but what is seen like this is a flat game.
		const vec3 forward = -vec3(WorldMatrix(world, camera)[2]);
		ears.IsFlat = forward.z < -0.999f * glm::length(forward);
	}
	if (ears.At == Entity::None)
		return ears;

	const Placement placement = FromMatrix(WorldMatrix(world, ears.At));
	ears.Position = placement.Position;
	if (!ears.IsFlat)
		ears.Right = placement.Rotation * vec3(1, 0, 0);
	return ears;
}

AudioWorld::AudioWorld(World& world, AssetView& assets, const AudioSettings& settings, int stepsPerSecond)
	: m_World(world),
	  m_Assets(assets),
	  m_StepsPerSecond(stepsPerSecond),
	  m_MostSounds(settings.MostSounds),
	  m_AssetRevision(assets.Revision()),
	  m_Mixer(std::make_shared<AudioMixer>())
{
	m_Master.Go(CleanVolume(settings.Volume), 0);
	for (const SoundGroup& group : settings.Groups)
		m_Groups.emplace_back(group.Name).Volume.Go(CleanVolume(group.Volume), 0);
}

AudioWorld::~AudioWorld() = default;

// --- one step ---

void AudioWorld::Step()
{
	// So many frames that they come out right over a second, whatever its steps are.
	const uint64_t from = m_StepCount * AudioMixer::Rate / static_cast<uint64_t>(m_StepsPerSecond);
	++m_StepCount;
	const uint32_t frames =
		static_cast<uint32_t>(m_StepCount * AudioMixer::Rate / static_cast<uint64_t>(m_StepsPerSecond) - from);
	const double seconds = 1.0 / m_StepsPerSecond;

	RefreshSounds();
	if (m_StepCount == 1) // What the scene has is read before the game begins, not when it is needed.
		m_World.Each<SoundSource>(
			[this](Entity, const SoundSource& source)
			{
				if (source.Sound)
					Load(source.Sound);
			});
	FollowSources();

	bool areSeveral = false;
	m_Ears = FindEars(m_World, &areSeveral);
	if (areSeveral)
		WarnOnce("several listeners", "There are several SoundListeners. The first in the outliner counts");

	m_Master.Step(seconds);
	for (Group& group : m_Groups)
		group.Volume.Step(seconds);
	for (Voice& voice : m_Voices)
	{
		voice.Volume.Step(seconds);
		voice.Fade.Step(seconds);
		if (voice.Owner != Entity::None && voice.How.At && m_World.IsAlive(voice.Owner))
			voice.How.At = vec3(WorldMatrix(m_World, voice.Owner)[3]);
		Listen(voice);
	}
	Choose(frames);
	m_Mixer->Advance(frames, m_Recording);
	MoveOn(frames);
	m_Events = std::move(m_NextEvents);
	m_NextEvents.clear();
}

// Brings the voices of the components into line with them.
void AudioWorld::FollowSources()
{
	for (auto at = m_Sources.begin(); at != m_Sources.end();)
	{
		if (m_World.IsAlive(at->first) && m_World.Has<SoundSource>(at->first))
		{
			++at;
			continue;
		}
		if (Voice* voice = Find(at->second))
			End(*voice, 0);
		at = m_Sources.erase(at);
	}

	m_World.Each<SoundSource>(
		[this](Entity entity, SoundSource& source)
		{
			const auto known = m_Sources.find(entity);
			Voice* voice = known == m_Sources.end() ? nullptr : Find(known->second);
			const bool beginsAgain = std::exchange(source.BeginsAgain, false);
			const float fade = Clean(source.FadeSeconds, 0, 1e6f, 0);
			const bool isWanted = source.IsPlaying && source.Sound;
			if (voice && (!isWanted || beginsAgain || voice->How.Sound != source.Sound))
			{
				End(*voice, fade);
				voice = nullptr;
			}
			if (!isWanted)
			{
				if (known != m_Sources.end())
					m_Sources.erase(known);
				source.Seconds = 0;
				return;
			}

			if (!voice)
			{
				voice = Begin({.Sound = source.Sound,
								  .Pitch = source.Pitch,
								  .Loops = source.Loops,
								  .FadeSeconds = fade,
								  .Start = source.Start},
					entity);
				if (!voice)
				{
					source.IsPlaying = false;
					return;
				}
				m_Sources.insert_or_assign(entity, voice->Number);
			}
			voice->How.At.reset();
			if (source.IsInSpace)
				voice->How.At = vec3(0.0f); // Where it is, is found out below.
			voice->How.Pitch = source.Pitch;
			voice->How.Loops = source.Loops;
			voice->How.Near = source.Near;
			voice->How.Far = source.Far;
			voice->How.Falloff = source.Falloff;
			voice->How.Priority = source.Priority;
			voice->Volume.Go(CleanVolume(source.Volume), 0);
			voice->Group = FindGroup(source.Group);
		});
}

void AudioWorld::Listen(Voice& voice) const
{
	const SoundPlay& how = voice.How;
	voice.Loudness = voice.Fade.Value * voice.Volume.Value * m_Master.Value *
					 (voice.Group < 0 ? 1.0f : m_Groups[static_cast<size_t>(voice.Group)].Volume.Value);
	voice.Distance = 0;
	const bool isStereo = voice.What->Channels == 2;
	if (!how.At)
	{
		const float gain = voice.Loudness;
		voice.Gain = isStereo ? vec4(gain, 0, 0, gain) : vec4(gain, 0, gain, 0);
		return;
	}

	vec3 way = *how.At - m_Ears.Position;
	if (m_Ears.IsFlat)
		way.z = 0;
	voice.Distance = glm::length(way);
	voice.Loudness *= FalloffAt(voice.Distance, how.Near, how.Far, how.Falloff);
	// From -1, at the left, to 1. What is as near as Near is all around, so nothing jumps from one side to the other
	// when it passes. The sum of the squares of both sides is always 1.
	const float side = glm::dot(m_Ears.Right, way) / std::hypot(voice.Distance, how.Near);
	const float angle = (Clean(side, -1, 1, 0) + 1) * (std::numbers::pi_v<float> / 4);
	const float left = voice.Loudness * std::cos(angle), right = voice.Loudness * std::sin(angle);
	// Both channels come from the one place.
	voice.Gain = isStereo ? vec4(left, left, right, right) * 0.5f : vec4(left, 0, right, 0);
}

// Decides which are heard, and tells the mixer what is new.
void AudioWorld::Choose(uint32_t frames)
{
	std::vector<Voice*> heard;
	for (Voice& voice : m_Voices)
	{
		voice.IsLeftOut = false;
		// What begins softly is let in at once, or its first step would be missing.
		if (voice.Loudness > s_Inaudible)
			heard.push_back(&voice);
	}
	if (heard.size() > static_cast<size_t>(m_MostSounds))
	{
		const auto weight = [](const Voice& voice) { return voice.Loudness * (voice.MixerNumber ? s_Staying : 1.0f); };
		std::ranges::sort(heard,
			[&weight](const Voice* a, const Voice* b)
			{
				if (a->How.Priority != b->How.Priority)
					return a->How.Priority > b->How.Priority;
				if (weight(*a) != weight(*b))
					return weight(*a) > weight(*b);
				return a->Number < b->Number;
			});
		for (size_t at = static_cast<size_t>(m_MostSounds); at < heard.size(); ++at)
			heard[at]->IsLeftOut = true;
	}

	std::vector<MixerChange> changes;
	for (Voice& voice : m_Voices)
	{
		const bool wasLeftOut = voice.WasLeftOut;
		voice.WasLeftOut = voice.IsLeftOut;
		if (voice.IsLeftOut != wasLeftOut)
			Note(voice.IsLeftOut ? SoundEventKind::LeftOut : SoundEventKind::Returns, voice);

		const double step = static_cast<double>(voice.What->Rate) / AudioMixer::Rate * CleanPitch(voice.How.Pitch);
		if (voice.Loudness <= s_Inaudible || voice.IsLeftOut)
		{
			if (voice.MixerNumber)
				changes.push_back({.Act = MixerAct::Stop,
					.Number = voice.MixerNumber,
					.Frames = voice.IsLeftOut ? AudioMixer::FadeFrames : frames});
			voice.MixerNumber = 0;
		}
		else if (!voice.MixerNumber)
		{
			voice.MixerNumber = ++m_LastMixerNumber;
			// From its very beginning it is there at once: the first moment of a shot is what makes it one.
			const bool isWhole = voice.IsNew && voice.Frame == 0 && voice.How.FadeSeconds < s_ShortestFade;
			changes.push_back({.Act = MixerAct::Start,
				.Number = voice.MixerNumber,
				.Frames = voice.Fade.Left > 0 ? frames : AudioMixer::FadeFrames / 2,
				.Gain = voice.Gain,
				.Step = step,
				.Loops = voice.How.Loops,
				.What = voice.What,
				.From = voice.Frame,
				.Group = voice.Group,
				.ComesOutOfSilence = !isWhole});
		}
		else if (voice.Gain != voice.SentGain || step != voice.SentStep || voice.How.Loops != voice.SentLoops)
			changes.push_back({.Act = MixerAct::Set,
				.Number = voice.MixerNumber,
				.Frames = frames,
				.Gain = voice.Gain,
				.Step = step,
				.Loops = voice.How.Loops});
		voice.SentGain = voice.Gain;
		voice.SentStep = step;
		voice.SentLoops = voice.How.Loops;
		voice.IsNew = false;
	}
	for (const uint64_t number : m_ToStop)
		changes.push_back({.Act = MixerAct::Stop, .Number = number, .Frames = AudioMixer::FadeFrames});
	m_ToStop.clear();
	if (!changes.empty())
		m_Mixer->Submit(std::move(changes));
}

void AudioWorld::MoveOn(uint32_t frames)
{
	for (Voice& voice : m_Voices)
	{
		const double length = static_cast<double>(voice.What->Frames);
		voice.Frame += frames * voice.SentStep;
		if (voice.Frame >= length - 0.001) // It is a sum of many numbers that are nearly right.
		{
			if (voice.How.Loops)
				voice.Frame = std::max(std::fmod(voice.Frame + 0.001, length) - 0.001, 0.0);
			else
				voice.IsOver = true;
		}
		if (voice.IsEnding && voice.Fade.Left == 0)
		{
			voice.IsOver = true;
			if (voice.MixerNumber)
				m_ToStop.push_back(voice.MixerNumber);
		}
		if (voice.IsOver)
			Note(SoundEventKind::Ends, voice);
	}
	std::erase_if(m_Voices, [](const Voice& voice) { return voice.IsOver; });

	for (auto at = m_Sources.begin(); at != m_Sources.end();)
	{
		SoundSource& source = *m_World.TryGet<SoundSource>(at->first);
		const Voice* voice = Find(at->second);
		source.Seconds = voice ? static_cast<float>(voice->Frame / voice->What->Rate) : 0;
		source.IsPlaying = voice != nullptr;
		at = voice ? std::next(at) : m_Sources.erase(at);
	}
}

// --- voices ---

AudioWorld::Voice* AudioWorld::Find(uint64_t number)
{
	const auto at = std::ranges::lower_bound(m_Voices, number, {}, &Voice::Number);
	return at != m_Voices.end() && at->Number == number ? &*at : nullptr;
}

AudioWorld::Voice* AudioWorld::Begin(const SoundPlay& how, Entity owner)
{
	std::shared_ptr<const Sound> sound = Load(how.Sound);
	if (!sound)
		return nullptr;
	if (m_Voices.size() >= s_MostVoices)
	{
		WarnOnce("too many",
			std::format("More than {} sounds were begun and are not over yet. No more are begun", s_MostVoices));
		return nullptr;
	}
	Voice& voice = m_Voices.emplace_back();
	voice.How = how;
	voice.How.Group = {};
	voice.Number = ++m_LastNumber;
	voice.Owner = owner;
	voice.What = std::move(sound);
	voice.Frame = std::round(static_cast<double>(Clean(how.Start, 0, 1e9f, 0)) * voice.What->Rate);
	if (how.Loops)
		voice.Frame = std::fmod(voice.Frame, static_cast<double>(voice.What->Frames));
	else // Behind its end it is over with this step.
		voice.Frame = std::min(voice.Frame, static_cast<double>(voice.What->Frames - 1));
	if (how.FadeSeconds >= s_ShortestFade)
	{
		voice.Fade.Value = 0;
		voice.Fade.Go(1, how.FadeSeconds);
	}
	Note(SoundEventKind::Begins, voice);
	return &voice;
}

void AudioWorld::End(Voice& voice, float fadeSeconds)
{
	if (fadeSeconds >= s_ShortestFade)
	{
		// One that is ending already does not take longer for it now.
		if (!voice.IsEnding || voice.Fade.Left > fadeSeconds)
			voice.Fade.Go(0, fadeSeconds);
		voice.IsEnding = true;
		return;
	}
	if (voice.MixerNumber)
		m_ToStop.push_back(voice.MixerNumber);
	Note(SoundEventKind::Ends, voice);
	m_Voices.erase(m_Voices.begin() + (&voice - m_Voices.data()));
}

SoundHandle AudioWorld::Play(const SoundPlay& how)
{
	Voice* voice = Begin(how, Entity::None);
	if (!voice)
		return {};
	voice->Volume.Go(CleanVolume(how.Volume), 0);
	voice->Group = FindGroup(how.Group);
	return {voice->Number};
}

void AudioWorld::Prepare(AssetId sound)
{
	Load(sound);
}

bool AudioWorld::IsPlaying(SoundHandle sound) const
{
	return Find(sound.Number) != nullptr;
}

float AudioWorld::SecondsOf(SoundHandle sound) const
{
	const Voice* voice = Find(sound.Number);
	return voice ? static_cast<float>(voice->Frame / voice->What->Rate) : 0;
}

void AudioWorld::Stop(SoundHandle sound, float fadeSeconds)
{
	if (Voice* voice = Find(sound.Number))
		End(*voice, Clean(fadeSeconds, 0, 1e6f, 0));
}

void AudioWorld::SetVolume(SoundHandle sound, float volume, float fadeSeconds)
{
	if (Voice* voice = Find(sound.Number))
		voice->Volume.Go(CleanVolume(volume), Clean(fadeSeconds, 0, 1e6f, 0));
}

void AudioWorld::SetPitch(SoundHandle sound, float pitch)
{
	if (Voice* voice = Find(sound.Number))
		voice->How.Pitch = pitch;
}

void AudioWorld::Move(SoundHandle sound, const vec3& to)
{
	Voice* voice = Find(sound.Number);
	if (voice && voice->How.At)
		voice->How.At = to;
}

std::vector<PlayingSound> AudioWorld::Playing() const
{
	std::vector<PlayingSound> playing;
	for (const Voice& voice : m_Voices)
	{
		PlayingSound& sound = playing.emplace_back();
		sound.Handle = {voice.Number};
		sound.Owner = voice.Owner;
		sound.Sound = voice.How.Sound;
		sound.Group = voice.Group < 0 ? std::string(s_MasterGroup) : m_Groups[static_cast<size_t>(voice.Group)].Name;
		sound.Seconds = static_cast<float>(voice.Frame / voice.What->Rate);
		sound.Length = static_cast<float>(voice.What->Seconds());
		sound.Loops = voice.How.Loops;
		sound.IsEnding = voice.IsEnding;
		sound.Volume = voice.Loudness;
		sound.At = voice.How.At;
		sound.Distance = voice.Distance;
		sound.IsHeard = voice.MixerNumber != 0;
		sound.IsLeftOut = voice.IsLeftOut;
	}
	return playing;
}

// --- groups ---

int AudioWorld::FindGroup(std::string_view name)
{
	const auto at = std::ranges::find(m_Groups, name, &Group::Name);
	if (at != m_Groups.end())
		return static_cast<int>(at - m_Groups.begin());
	if (!name.empty() && name != s_MasterGroup)
		WarnOnce(std::format("group {}", name),
			std::format("There is no volume group \"{}\" in the project's Audio.Groups. What is in it is only made "
						"louder and softer together with everything",
				name));
	return -1;
}

void AudioWorld::SetGroupVolume(std::string_view group, float volume, float fadeSeconds)
{
	const int at = FindGroup(group);
	if (at < 0 && group != s_MasterGroup)
		return;
	Ramp& ramp = at < 0 ? m_Master : m_Groups[static_cast<size_t>(at)].Volume;
	ramp.Go(CleanVolume(volume), Clean(fadeSeconds, 0, 1e6f, 0));
}

float AudioWorld::GroupVolume(std::string_view group) const
{
	if (group == s_MasterGroup)
		return m_Master.Value;
	const auto at = std::ranges::find(m_Groups, group, &Group::Name);
	return at == m_Groups.end() ? 0 : at->Volume.Value;
}

std::vector<SoundGroup> AudioWorld::Groups() const
{
	std::vector<SoundGroup> groups{{std::string(s_MasterGroup), m_Master.Value}};
	for (const Group& group : m_Groups)
		groups.push_back({group.Name, group.Volume.Value});
	return groups;
}

// --- assets ---

std::shared_ptr<const Sound> AudioWorld::Load(AssetId id)
{
	const auto known = m_Sounds.find(id);
	if (known != m_Sounds.end())
		return known->second;
	Result<std::shared_ptr<const Sound>> loaded = m_Assets.Load<Sound>(id);
	if (!loaded)
		WarnOnce(std::format("sound {}", id.ToText()),
			std::format("A sound cannot be played: {}", loaded.GetError().Describe()));
	return m_Sounds.emplace(id, loaded ? loaded.Take() : nullptr).first->second;
}

// Somebody may have replaced a file while the game is played. What plays goes on as it was; the next time it is the new
// one.
void AudioWorld::RefreshSounds()
{
	if (m_AssetRevision == m_Assets.Revision())
		return;
	m_AssetRevision = m_Assets.Revision();
	// The old ones are held until the end, so that those that have not changed need not be read again.
	const std::unordered_map<AssetId, std::shared_ptr<const Sound>> old = std::exchange(m_Sounds, {});
	for (const auto& [id, sound] : old)
		if (sound)
			Load(id);
}

void AudioWorld::WarnOnce(std::string key, std::string_view message)
{
	if (m_Warned.insert(std::move(key)).second)
		Log::Warning("Sound", "{}", message);
}

void AudioWorld::Note(SoundEventKind kind, const Voice& voice)
{
	m_NextEvents.push_back({kind, {voice.Number}, voice.Owner, voice.How.Sound});
}

} // namespace Engine
