#pragma once
// The components that sound, and what a project says about sound. docs/AUDIO.md tells how it works.
//
// While a game is played they are also how its code reaches a sound: it sets IsPlaying to begin and to end it, and may
// change everything else at any time. What belongs to no entity is played through AudioAccess (AudioView.h).
#include "Engine/Core/Id.h"
#include "Engine/Core/Result.h"
#include "Engine/Reflect/Type.h"

#include <string>
#include <string_view>
#include <vector>

namespace Engine
{

// How a sound gets weaker with its distance.
enum class SoundFalloff : uint8_t
{
	Natural,
	Linear,
};
void Describe(EnumBuilder<SoundFalloff>& type);

// From 1 up to `near` to 0 at `far` and beyond.
float FalloffAt(float distance, float near, float far, SoundFalloff falloff);

// Lets an entity be heard.
struct SoundSource
{
	AssetId Sound;
	bool IsPlaying = true;
	bool Loops = false;
	float Volume = 1;
	float Pitch = 1;
	std::string Group = "Effects";
	bool IsInSpace = true;
	float Near = 1;
	float Far = 30;
	SoundFalloff Falloff = SoundFalloff::Natural;
	float FadeSeconds = 0;
	float Start = 0;
	int Priority = 0;

	// --- while a game is played; not saved ---
	float Seconds = 0;        // How far into the sound it is.
	bool BeginsAgain = false; // With the next step.

	void Play() // From its beginning, also when it is being played already.
	{
		IsPlaying = true;
		BeginsAgain = true;
	}
};
void Describe(StructBuilder<SoundSource>& type);

// Where the game is heard from.
struct SoundListener
{
};
void Describe(StructBuilder<SoundListener>& type);

// Sounds name one, and are made louder and softer together with it. The project has the list.
struct SoundGroup
{
	static constexpr size_t Most = 32;

	std::string Name;
	float Volume = 1;
};
void Describe(StructBuilder<SoundGroup>& type);

// What everything together is called wherever a group is named.
inline constexpr std::string_view s_MasterGroup = "Master";

// Of a project.
struct AudioSettings
{
	float Volume = 1; // Of everything.
	std::vector<SoundGroup> Groups{{"Music"}, {"Effects"}, {"Voices"}};
	int MostSounds = 64;
};
void Describe(StructBuilder<AudioSettings>& type);

} // namespace Engine
