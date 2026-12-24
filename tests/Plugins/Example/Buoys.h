#pragma once
// What both modules of the example know: its data.
#include "Engine/PluginApi/Plugin.h"

namespace Buoys
{

using namespace Engine;

// Moves the entity's Transform up and down while a game runs.
struct Buoy
{
	float Height = 0.5f;
	AssetId Wave;
	AssetId Splash;

	// --- while a game is played; not saved ---
	SoundHandle Splashing;
};
inline void Describe(StructBuilder<Buoy>& type)
{
	type.Name("Buoy").Version(2);
	type.Field("Height", &Buoy::Height, {.Unit = "m", .Min = 0, .Max = 10});
	type.Field("Wave", &Buoy::Wave, {.Note = "Null: as the project's settings say", .AssetKind = "example.buoys/Wave"});
	type.Field("Splash", &Buoy::Splash, {.Note = "Heard there again and again. Null: nothing", .AssetKind = "Sound"});
	type.Upgrade(1,
		[](Json& fields)
		{
			if (const Json* height = fields.Find("Amplitude"))
				fields.Set("Height", Json(*height));
			fields.Remove("Amplitude");
		});
}

// A kind of asset of its own, made in the editor and saved as a .wave file.
struct Wave
{
	static constexpr const char* s_AssetKind = "example.buoys/Wave";
	float Seconds = 2; // From one crest to the next.
};
inline void Describe(StructBuilder<Wave>& type)
{
	type.Name("Wave").Field("Seconds", &Wave::Seconds, {.Unit = "s", .Min = 0.1, .Max = 60});
}

struct ProjectChoices
{
	float WaveSeconds = 4;
	int MostSides = 4; // Of the cones that the provider has.
};
inline void Describe(StructBuilder<ProjectChoices>& type)
{
	type.Name("ProjectChoices");
	type.Field("WaveSeconds", &ProjectChoices::WaveSeconds, {.Unit = "s", .Min = 0.1, .Max = 60});
	type.Field("MostSides", &ProjectChoices::MostSides, {.Min = 3, .Max = 12});
}

struct UserChoices
{
	std::string Greeting = "hello";
};
inline void Describe(StructBuilder<UserChoices>& type)
{
	type.Name("UserChoices").Field("Greeting", &UserChoices::Greeting);
}

} // namespace Buoys
