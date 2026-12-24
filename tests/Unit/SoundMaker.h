#pragma once
// Sounds for tests: made of numbers, and looked at as numbers. Nothing of it is ever played.
#include "Engine/Audio/AudioMixer.h"
#include "Engine/Audio/Sound.h"
#include "Engine/Core/File.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstring>
#include <numbers>
#include <span>
#include <string_view>
#include <vector>

namespace Tests
{

using namespace Engine;

inline std::vector<std::byte> FromHex(std::string_view hex)
{
	std::vector<std::byte> bytes;
	const auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
	for (size_t i = 0; i + 1 < hex.size(); i += 2)
		bytes.push_back(std::byte(digit(hex[i]) * 16 + digit(hex[i + 1])));
	return bytes;
}

// `cycles`: how often it goes up and down in a second.
inline std::vector<float> Tone(double cycles, size_t frames, float volume = 0.5f, int rate = AudioMixer::Rate)
{
	std::vector<float> samples(frames);
	for (size_t at = 0; at < frames; ++at)
		samples[at] = volume * static_cast<float>(std::sin(2 * std::numbers::pi * cycles * static_cast<double>(at) /
														   static_cast<double>(rate)));
	return samples;
}

// The same number throughout: whatever happens to its volume can be read off it.
inline std::vector<float> Steady(size_t frames, float volume = 0.5f)
{
	return std::vector<float>(frames, volume);
}

// A WAV file with numbers of 32 bits, so that what goes in comes out.
inline std::vector<std::byte> MakeWav(
	std::span<const float> samples, int channels = 1, int rate = AudioMixer::Rate, uint32_t claimedBytes = 0)
{
	std::vector<std::byte> bytes;
	const auto text = [&](std::string_view word)
	{
		for (const char c : word)
			bytes.push_back(std::byte(c));
	};
	const auto number = [&](uint32_t value, int size)
	{
		for (int at = 0; at < size; ++at)
			bytes.push_back(std::byte(value >> (8 * at)));
	};
	const uint32_t size = claimedBytes ? claimedBytes : static_cast<uint32_t>(samples.size_bytes());
	text("RIFF");
	number(36 + size, 4);
	text("WAVEfmt ");
	number(16, 4);
	number(3, 2);
	number(static_cast<uint32_t>(channels), 2);
	number(static_cast<uint32_t>(rate), 4);
	number(static_cast<uint32_t>(rate * channels * 4), 4);
	number(static_cast<uint32_t>(channels * 4), 2);
	number(32, 2);
	text("data");
	number(size, 4);
	const auto data = std::as_bytes(samples);
	bytes.insert(bytes.end(), data.begin(), data.end());
	return bytes;
}

inline std::shared_ptr<const Sound> MakeSound(std::vector<float> samples, int channels = 1, int rate = AudioMixer::Rate)
{
	auto sound = std::make_shared<Sound>();
	sound->Rate = rate;
	sound->Channels = channels;
	sound->Frames = samples.size() / static_cast<size_t>(channels);
	sound->Samples = std::move(samples);
	return sound;
}

inline std::vector<float> Side(std::span<const float> stereo, size_t side) // 0: left.
{
	std::vector<float> samples;
	for (size_t at = side; at < stereo.size(); at += 2)
		samples.push_back(stereo[at]);
	return samples;
}

inline float Peak(std::span<const float> samples)
{
	float peak = 0;
	for (const float sample : samples)
		peak = std::max(peak, std::abs(sample));
	return peak;
}

inline float Loudness(std::span<const float> samples) // The root of the mean of the squares.
{
	double sum = 0;
	for (const float sample : samples)
		sum += static_cast<double>(sample) * static_cast<double>(sample);
	return samples.empty() ? 0 : static_cast<float>(std::sqrt(sum / static_cast<double>(samples.size())));
}

// The largest step from one frame to the next. A click is one that the sound itself does not have.
inline float LargestStep(std::span<const float> samples)
{
	float largest = 0;
	for (size_t at = 1; at < samples.size(); ++at)
		largest = std::max(largest, std::abs(samples[at] - samples[at - 1]));
	return largest;
}

inline float LargestDifference(std::span<const float> a, std::span<const float> b)
{
	REQUIRE_EQ(a.size(), b.size());
	float largest = 0;
	for (size_t at = 0; at < a.size(); ++at)
		largest = std::max(largest, std::abs(a[at] - b[at]));
	return largest;
}

inline int Crossings(std::span<const float> samples) // How often it goes from below 0 to above.
{
	int count = 0;
	for (size_t at = 1; at < samples.size(); ++at)
		count += samples[at - 1] < 0 && samples[at] >= 0;
	return count;
}

} // namespace Tests
