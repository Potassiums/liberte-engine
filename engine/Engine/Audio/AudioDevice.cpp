#include "Engine/Audio/AudioDevice.h"

#include "Engine/Audio/AudioMixer.h"

#include <miniaudio.h>

#include <atomic>
#include <cstdlib>
#include <format>

namespace Engine
{

struct AudioDevice::Parts
{
	~Parts()
	{
		if (HasDevice)
			ma_device_uninit(&Device); // Waits until the last call of Fill is over.
		if (HasContext)
			ma_context_uninit(&Context);
	}
	static void OnData(ma_device* device, void* output, const void*, ma_uint32 frames)
	{
		Parts& parts = *static_cast<Parts*>(device->pUserData);
		parts.Calls.fetch_add(1, std::memory_order_relaxed);
		parts.Fill({static_cast<float*>(output), static_cast<size_t>(frames) * 2});
	}

	std::function<void(std::span<float>)> Fill;
	std::atomic<uint64_t> Calls = 0;
	ma_context Context{};
	ma_device Device{};
	bool HasContext = false;
	bool HasDevice = false;
};

AudioDevice::AudioDevice() = default;
AudioDevice::~AudioDevice() = default;

static bool IsSilenced()
{
#ifdef _MSC_VER
	size_t size = 0;
	return getenv_s(&size, nullptr, 0, AudioDevice::s_SilenceVariable) == 0 && size > 0;
#else
	return std::getenv(AudioDevice::s_SilenceVariable) != nullptr;
#endif
}

Result<std::unique_ptr<AudioDevice>> AudioDevice::Open(
	AudioDeviceKind kind, std::function<void(std::span<float> stereo)> fill)
{
	if (kind == AudioDeviceKind::Speakers && IsSilenced())
		return Error{std::format("The environment variable {} is set, so nothing is played", s_SilenceVariable)};

	std::unique_ptr<AudioDevice> device(new AudioDevice);
	device->m_Parts = std::make_unique<Parts>();
	Parts& parts = *device->m_Parts;
	parts.Fill = std::move(fill);

	const auto failure = [](std::string_view what, ma_result result)
	{ return Error{std::format("{}: {}", what, ma_result_description(result))}; };
	const ma_backend pretended = ma_backend_null;
	const bool isPretended = kind == AudioDeviceKind::Pretended;
	// Named one by one: left to itself, it would pretend to play where there is nothing to play with.
	const ma_backend real[] = {ma_backend_wasapi, ma_backend_coreaudio, ma_backend_pulseaudio, ma_backend_alsa};
	const ma_context_config contextConfig = ma_context_config_init();
	ma_result result = ma_context_init(
		isPretended ? &pretended : real, isPretended ? 1 : ma_uint32{std::size(real)}, &contextConfig, &parts.Context);
	if (result != MA_SUCCESS)
		return failure("The system's sound cannot be used", result);
	parts.HasContext = true;

	ma_device_config config = ma_device_config_init(ma_device_type_playback);
	config.playback.format = ma_format_f32;
	config.playback.channels = 2;
	config.sampleRate = AudioMixer::Rate;
	config.periodSizeInMilliseconds = 10;
	config.dataCallback = Parts::OnData;
	config.pUserData = &parts;
	result = ma_device_init(&parts.Context, &config, &parts.Device);
	if (result != MA_SUCCESS)
		return failure("There is nothing to play sounds with", result);
	parts.HasDevice = true;
	result = ma_device_start(&parts.Device);
	if (result != MA_SUCCESS)
		return failure("The speakers do not begin to play", result);
	device->m_Name = parts.Device.playback.name;
	return device;
}

uint64_t AudioDevice::Calls() const
{
	return m_Parts->Calls.load(std::memory_order_relaxed);
}

} // namespace Engine
