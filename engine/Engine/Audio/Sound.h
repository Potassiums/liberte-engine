#pragma once
// A sound as an asset. Short ones are held in memory as numbers, long ones are read from their file while they play.
#include "Engine/Assets/Asset.h"
#include "Engine/Reflect/Type.h"

#include <cstdint>
#include <filesystem>
#include <vector>

namespace Engine
{

enum class SoundReading : uint8_t
{
	Automatic,
	Held,
	Streamed,
};
void Describe(EnumBuilder<SoundReading>& type);

struct SoundSettings // How a file is imported.
{
	SoundReading Reading = SoundReading::Automatic;
};
void Describe(StructBuilder<SoundSettings>& type);

// Where the bytes of a WAV, FLAC or MP3 file lie: in a file of its own, or in a part of another one.
struct SoundPlace
{
	std::filesystem::path Path;
	uint64_t Offset = 0;
	uint64_t Size = 0;
};

struct Sound
{
	static constexpr const char* s_AssetKind = "Sound";
	// Longer ones are streamed unless their settings say something else. Held, it is up to 4 MB.
	static constexpr double LongestHeld = 10;

	int Rate = 48000; // Frames in a second. A frame is one number for each channel.
	int Channels = 1; // 1, or 2: left and right.
	uint64_t Frames = 0;
	std::vector<float> Samples; // From -1 to 1, frame by frame. Empty: it is streamed from its Place.
	SoundPlace Place;

	bool IsStreamed() const { return Samples.empty(); }
	double Seconds() const { return static_cast<double>(Frames) / Rate; }
};

AssetImporter MakeSoundImporter(); // WAV, FLAC and MP3.

} // namespace Engine
