#include "Engine/Audio/SoundDecoder.h"

#include "Engine/Core/File.h"

#include <miniaudio.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>

namespace Engine
{

namespace
{

constexpr int LowestRate = 1000, HighestRate = 384000;
// Louder than any sound means to be. More of it is damage, and would be heard as such.
constexpr float LoudestSample = 16;

// The bytes of a file, read in large blocks. The file is only open while a block is read, because somebody may want to
// rename or replace it while the music plays.
class SoundBytes
{
public:
	explicit SoundBytes(SoundPlace place)
		: m_Place(std::move(place))
	{
	}

	size_t Read(void* target, size_t count)
	{
		size_t done = 0;
		while (done < count && m_At < m_Place.Size)
		{
			if (m_At < m_BlockAt || m_At >= m_BlockAt + m_Block.size())
				if (!ReadBlock())
					break;
			const size_t from = static_cast<size_t>(m_At - m_BlockAt);
			const size_t size = std::min(count - done, m_Block.size() - from);
			std::memcpy(static_cast<char*>(target) + done, m_Block.data() + from, size);
			done += size;
			m_At += size;
		}
		return done;
	}

	bool Seek(int64_t offset, ma_seek_origin origin)
	{
		const uint64_t from = origin == ma_seek_origin_start     ? 0
							  : origin == ma_seek_origin_current ? m_At
																 : m_Place.Size;
		const int64_t to = static_cast<int64_t>(from) + offset;
		if (to < 0 || static_cast<uint64_t>(to) > m_Place.Size)
			return false;
		m_At = static_cast<uint64_t>(to);
		return true;
	}

private:
	static constexpr uint64_t s_BlockSize = 256 * 1024;

	bool ReadBlock()
	{
		m_BlockAt = m_At;
		m_Block.resize(static_cast<size_t>(std::min(s_BlockSize, m_Place.Size - m_At)));
		std::ifstream file(m_Place.Path, std::ios::binary);
		file.seekg(static_cast<std::streamoff>(m_Place.Offset + m_At));
		file.read(m_Block.data(), static_cast<std::streamsize>(m_Block.size()));
		m_Block.resize(static_cast<size_t>(file.gcount()));
		return !m_Block.empty();
	}

	SoundPlace m_Place;
	uint64_t m_At = 0;
	uint64_t m_BlockAt = 0;
	std::vector<char> m_Block;
};

ma_result OnRead(ma_decoder* decoder, void* target, size_t count, size_t* read)
{
	const size_t done = static_cast<SoundBytes*>(decoder->pUserData)->Read(target, count);
	if (read)
		*read = done;
	return done == 0 && count > 0 ? MA_AT_END : MA_SUCCESS;
}

ma_result OnSeek(ma_decoder* decoder, ma_int64 offset, ma_seek_origin origin)
{
	return static_cast<SoundBytes*>(decoder->pUserData)->Seek(offset, origin) ? MA_SUCCESS : MA_BAD_SEEK;
}

} // namespace

struct SoundDecoder::Parts
{
	explicit Parts(const SoundPlace& place)
		: Bytes(place)
	{
	}
	~Parts() { Close(); }

	bool Open(int channels, bool findsPlaces) // 0 channels: as many as the file has.
	{
		Close();
		Bytes.Seek(0, ma_seek_origin_start);
		ma_decoder_config config = ma_decoder_config_init(ma_format_f32, static_cast<ma_uint32>(channels), 0);
		config.seekPointCount = findsPlaces ? 256 : 0;
		IsOpen = ma_decoder_init(OnRead, OnSeek, &Bytes, &config, &Decoder) == MA_SUCCESS;
		return IsOpen;
	}
	void Close()
	{
		if (IsOpen)
			ma_decoder_uninit(&Decoder);
		IsOpen = false;
	}

	SoundBytes Bytes;
	ma_decoder Decoder{};
	bool IsOpen = false;
	int Rate = 0;
	int Channels = 0;
};

SoundDecoder::SoundDecoder() = default;
SoundDecoder::~SoundDecoder() = default;

Result<std::unique_ptr<SoundDecoder>> SoundDecoder::Open(const SoundPlace& place, bool findsPlaces)
{
	const std::string path = PathToUtf8(place.Path);
	std::error_code code;
	if (!std::filesystem::is_regular_file(place.Path, code))
		return Error{"does not exist or cannot be read", path};

	std::unique_ptr<SoundDecoder> decoder(new SoundDecoder);
	decoder->m_Parts = std::make_unique<Parts>(place);
	Parts& parts = *decoder->m_Parts;
	const Error notUnderstood{"is no sound that can be read: it has to be a WAV, FLAC or MP3 file", path};
	if (!parts.Open(0, findsPlaces))
		return notUnderstood;

	ma_uint32 channels = 0, rate = 0;
	if (ma_decoder_get_data_format(&parts.Decoder, nullptr, &channels, &rate, nullptr, 0) != MA_SUCCESS ||
		channels == 0)
		return notUnderstood;
	if (rate < LowestRate || rate > HighestRate)
		return Error{std::format("has {} samples in a second, which cannot be played: it has to be {} to {}", rate,
						 LowestRate, HighestRate),
			path};
	if (channels > 2 && !parts.Open(2, findsPlaces))
		return notUnderstood;
	parts.Rate = static_cast<int>(rate);
	parts.Channels = static_cast<int>(std::min<ma_uint32>(channels, 2));
	return decoder;
}

int SoundDecoder::Rate() const
{
	return m_Parts->Rate;
}

int SoundDecoder::Channels() const
{
	return m_Parts->Channels;
}

uint64_t SoundDecoder::Frames()
{
	ma_uint64 frames = 0;
	return ma_decoder_get_length_in_pcm_frames(&m_Parts->Decoder, &frames) == MA_SUCCESS ? frames : 0;
}

size_t SoundDecoder::Read(std::span<float> samples)
{
	const size_t channels = static_cast<size_t>(m_Parts->Channels), frames = samples.size() / channels;
	size_t done = 0;
	while (done < frames)
	{
		ma_uint64 read = 0;
		const ma_result result =
			ma_decoder_read_pcm_frames(&m_Parts->Decoder, samples.data() + done * channels, frames - done, &read);
		done += static_cast<size_t>(read);
		if (result != MA_SUCCESS || read == 0)
			break;
	}
	for (float& sample : samples.first(done * channels))
		sample = std::isfinite(sample) ? std::clamp(sample, -LoudestSample, LoudestSample) : 0;
	return done;
}

bool SoundDecoder::Seek(uint64_t frame)
{
	return ma_decoder_seek_to_pcm_frame(&m_Parts->Decoder, frame) == MA_SUCCESS;
}

} // namespace Engine
