#include "Engine/Audio/SoundStream.h"

#include "Engine/Audio/SoundDecoder.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"

#include <algorithm>
#include <cstring>

namespace Engine
{

SoundStream::SoundStream(std::shared_ptr<const Sound> sound, uint64_t from, bool loops)
	: m_Sound(std::move(sound)),
	  m_Ring(static_cast<size_t>(RingFrames) * static_cast<size_t>(m_Sound->Channels)),
	  m_From(from),
	  m_End(from),
	  m_Released(from),
	  m_Loops(loops)
{
}

SoundStream::~SoundStream() = default;

void SoundStream::Read(int64_t from, size_t count, float* samples) const
{
	const size_t channels = static_cast<size_t>(m_Sound->Channels);
	const int64_t end = static_cast<int64_t>(End());
	const int64_t first = std::max({static_cast<int64_t>(m_From), end - static_cast<int64_t>(RingFrames), int64_t{0}});
	const int64_t last = from + static_cast<int64_t>(count);
	const int64_t begin = std::clamp(first, from, last), stop = std::clamp(end, begin, last);
	std::fill_n(samples, static_cast<size_t>(begin - from) * channels, 0.0f);
	for (int64_t at = begin; at < stop;)
	{
		const uint64_t place = static_cast<uint64_t>(at) % RingFrames;
		const int64_t size = std::min(stop - at, static_cast<int64_t>(RingFrames - place));
		std::copy_n(m_Ring.data() + place * channels, static_cast<size_t>(size) * channels,
			samples + static_cast<size_t>(at - from) * channels);
		at += size;
	}
	std::fill_n(
		samples + static_cast<size_t>(stop - from) * channels, static_cast<size_t>(last - stop) * channels, 0.0f);
}

bool SoundStream::WantsMore() const
{
	const uint64_t end = End();
	if (end > 0 && end % m_Sound->Frames == 0 && end != m_From && !m_Loops.load(std::memory_order_relaxed))
		return false; // It is all there.
	const uint64_t released = m_Released.load(std::memory_order_acquire);
	return released >= end || end - released <= RingFrames * 3 / 4;
}

void SoundStream::Fill(uint64_t ahead)
{
	const std::scoped_lock lock(m_Filling);
	const size_t channels = static_cast<size_t>(m_Sound->Channels);
	const uint64_t until = m_Released.load(std::memory_order_acquire) + std::min(ahead, RingFrames);
	for (uint64_t end = m_End.load(std::memory_order_relaxed); end < until;)
	{
		const uint64_t inSound = end % m_Sound->Frames;
		if (inSound == 0 && end != m_From)
		{
			if (!m_Loops.load(std::memory_order_relaxed))
				return;
			m_IsBroken = !m_Decoder || !m_Decoder->Seek(0);
		}
		if (!m_Decoder && end == m_From)
		{
			Result<std::unique_ptr<SoundDecoder>> opened = SoundDecoder::Open(m_Sound->Place, inSound > 0);
			if (opened)
			{
				m_Decoder = opened.Take();
				m_IsBroken = m_Decoder->Channels() != m_Sound->Channels || (inSound > 0 && !m_Decoder->Seek(inSound));
			}
			else
			{
				m_IsBroken = true;
				m_IsTold = true;
				Log::Warning("Sound", "{}", opened.GetError().Describe());
			}
		}
		const uint64_t place = end % RingFrames;
		const uint64_t count = std::min({until - end, RingFrames - place, m_Sound->Frames - inSound});
		Decode(m_Ring.data() + place * channels, count);
		end += count;
		m_End.store(end, std::memory_order_release);
	}
}

void SoundStream::Decode(float* samples, uint64_t count)
{
	const size_t channels = static_cast<size_t>(m_Sound->Channels), all = static_cast<size_t>(count) * channels;
	const size_t read = m_IsBroken ? 0 : m_Decoder->Read({samples, all}) * channels;
	if (read == all)
		return;
	std::fill_n(samples + read, all - read, 0.0f);
	m_IsBroken = true;
	if (!m_IsTold)
		Log::Warning("Sound", "{} ends earlier than it says, so it is silent from there on",
			PathToUtf8(m_Sound->Place.Path.filename()));
	m_IsTold = true;
}

} // namespace Engine
