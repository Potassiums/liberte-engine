#pragma once
// The sounds of one game: which there are, where they are and how loud that makes them. docs/AUDIO.md tells how.
//
// All of it goes by the steps of the game and nothing else, so the same game always sounds the same, and what it is
// told about a sound does not depend on speakers. What there is to be heard goes to its AudioMixer.
#include "Engine/Assets/Asset.h"
#include "Engine/Audio/AudioMixer.h"
#include "Engine/PluginApi/AudioView.h"
#include "Engine/World/World.h"

#include <set>
#include <unordered_map>

namespace Engine
{

struct PlayingSound // For those who want to know.
{
	SoundHandle Handle;
	Entity Owner = Entity::None; // With the SoundSource. None: it was played by itself.
	AssetId Sound;
	std::string Group;
	float Seconds = 0;
	float Length = 0; // In seconds of the sound.
	bool Loops = false;
	bool IsEnding = false; // It was stopped and fades.
	float Volume = 0;      // What is left of it after everything: its fade, its group, its distance.
	std::optional<vec3> At;
	float Distance = 0;     // From the listener, if it has a place.
	bool IsHeard = false;   // It is mixed, and not left out because there are too many or it is too soft.
	bool IsLeftOut = false; // There are too many.
};

enum class SoundEventKind : uint8_t
{
	Begins,
	Ends,    // It is over, or was stopped.
	LeftOut, // There are more than can be heard at once.
	Returns,
};

struct SoundEvent
{
	SoundEventKind Kind = SoundEventKind::Begins;
	SoundHandle Handle;
	Entity Owner = Entity::None;
	AssetId Sound;
};

struct Ears // Where the game is heard from.
{
	Entity At = Entity::None; // With the SoundListener or the Camera. None: there is neither.
	vec3 Position{0.0f};
	vec3 Right{1, 0, 0};
	bool IsFlat = false; // How far things are behind each other does not count.
};
// The listener's or, if there is none, the camera's. `areSeveral`: whether there are more listeners than one.
Ears FindEars(const World& world, bool* areSeveral = nullptr);

class AudioWorld final : public AudioAccess
{
public:
	// The world and the assets have to be there for as long as this is.
	AudioWorld(World& world, AssetView& assets, const AudioSettings& settings, int stepsPerSecond);
	~AudioWorld() override;

	// Takes in what the components say, and mixes as much as is heard during one step.
	void Step();

	SoundHandle Play(const SoundPlay& how) override;
	void Prepare(AssetId sound) override;
	bool IsPlaying(SoundHandle sound) const override;
	float SecondsOf(SoundHandle sound) const override;
	void Stop(SoundHandle sound, float fadeSeconds = 0) override;
	void SetVolume(SoundHandle sound, float volume, float fadeSeconds = 0) override;
	void SetPitch(SoundHandle sound, float pitch) override;
	void Move(SoundHandle sound, const vec3& to) override;
	void SetGroupVolume(std::string_view group, float volume, float fadeSeconds = 0) override;
	float GroupVolume(std::string_view group) const override;

	std::vector<PlayingSound> Playing() const;                      // In the order in which they began.
	std::span<const SoundEvent> Events() const { return m_Events; } // Of the last step.
	const Ears& Listener() const { return m_Ears; }
	std::vector<SoundGroup> Groups() const; // With their volumes as they are now. The first is Master.
	int MostSounds() const { return m_MostSounds; }
	const std::shared_ptr<AudioMixer>& Mixer() const { return m_Mixer; }
	// Adds everything that is heard from now on to `heard`: left and right in turn, at AudioMixer::Rate. Only while no
	// speakers play it. Null: no longer.
	void RecordInto(std::vector<float>* heard) { m_Recording = heard; }

private:
	static constexpr size_t s_MostVoices = 4096; // Also of those that are not heard.

	struct Ramp // Something on its way to a value.
	{
		float Value = 1;
		float To = 1;
		double Left = 0; // Seconds.

		void Go(float to, float seconds);
		void Step(double seconds);
	};
	struct Group
	{
		std::string Name;
		Ramp Volume;
	};
	struct Voice
	{
		SoundPlay How; // Its Group is empty; Loops, Pitch and what concerns its place are as they are now.
		uint64_t Number = 0;
		Entity Owner = Entity::None;
		std::shared_ptr<const Sound> What;
		int Group = -1;
		Ramp Volume;
		Ramp Fade;
		bool IsEnding = false; // Is over when it has faded.
		bool IsOver = false;
		double Frame = 0; // Of the sound.
		// --- in the mixer ---
		uint64_t MixerNumber = 0; // 0: it is not in it.
		bool IsNew = true;
		bool WasLeftOut = false;
		vec4 SentGain{0.0f};
		double SentStep = 0;
		bool SentLoops = false;
		// --- of this step ---
		vec4 Gain{0.0f};
		float Loudness = 0;
		float Distance = 0;
		bool IsLeftOut = false;
	};

	std::shared_ptr<const Sound> Load(AssetId id);
	void RefreshSounds();
	void WarnOnce(std::string key, std::string_view message);
	int FindGroup(std::string_view name); // -1: none but Master.
	Voice* Find(uint64_t number);
	const Voice* Find(uint64_t number) const { return const_cast<AudioWorld*>(this)->Find(number); }
	Voice* Begin(const SoundPlay& how, Entity owner);
	void End(Voice& voice, float fadeSeconds);
	void FollowSources();
	void Listen(Voice& voice) const; // Finds out how loud it is on each side.
	void Choose(uint32_t frames);
	void MoveOn(uint32_t frames);
	void Note(SoundEventKind kind, const Voice& voice);

	World& m_World;
	AssetView& m_Assets;
	int m_StepsPerSecond;
	int m_MostSounds;
	Ramp m_Master;
	std::vector<Group> m_Groups;
	std::unordered_map<AssetId, std::shared_ptr<const Sound>> m_Sounds; // Null: it cannot be read.
	uint64_t m_AssetRevision = 0;
	std::vector<Voice> m_Voices;                    // By their numbers.
	std::unordered_map<Entity, uint64_t> m_Sources; // Which voice each has.
	std::vector<uint64_t> m_ToStop;                 // In the mixer, with the next step.
	uint64_t m_LastNumber = 0;
	uint64_t m_LastMixerNumber = 0;
	uint64_t m_StepCount = 0;
	Ears m_Ears;
	std::vector<SoundEvent> m_Events;
	std::vector<SoundEvent> m_NextEvents;
	std::set<std::string> m_Warned;
	std::vector<float>* m_Recording = nullptr;
	std::shared_ptr<AudioMixer> m_Mixer; // Speakers may still fade it out when the game is gone.
};

} // namespace Engine
