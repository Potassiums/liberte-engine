#pragma once
// The computer's speakers, or headphones: whatever the system plays sounds with.
#include "Engine/Core/Result.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>

namespace Engine
{

enum class AudioDeviceKind : uint8_t
{
	Speakers,
	Pretended, // As quick as speakers but heard by nobody, for tests.
};

class AudioDevice
{
public:
	// Set in the environment, no program built on this engine opens the speakers, whatever it is told. The tests set
	// it.
	static constexpr const char* s_SilenceVariable = "ENGINE_NO_SOUND";

	// Calls `fill` from a thread of the system's from now on, with what is to be heard next: left and right in turn, at
	// AudioMixer::Rate. It is silent to begin with. Can take a tenth of a second.
	static Result<std::unique_ptr<AudioDevice>> Open(
		AudioDeviceKind kind, std::function<void(std::span<float> stereo)> fill);
	~AudioDevice();
	AudioDevice(const AudioDevice&) = delete;
	AudioDevice& operator=(const AudioDevice&) = delete;

	const std::string& Name() const { return m_Name; }
	uint64_t Calls() const; // How often `fill` was called. When that does not grow, the device is gone.

private:
	AudioDevice();

	struct Parts;
	std::unique_ptr<Parts> m_Parts;
	std::string m_Name;
};

} // namespace Engine
