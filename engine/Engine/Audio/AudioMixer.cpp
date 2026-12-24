#include "Engine/Audio/AudioMixer.h"

#include "Engine/Audio/SoundStream.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace Engine
{

namespace
{

constexpr uint64_t s_One = uint64_t{1} << 32; // One frame.
constexpr double MostStep = 128;              // Pitch 16 of a file with 384000 samples in a second.
constexpr float Ceiling = 0.98f;              // Louder than this nothing comes out.
constexpr float Recovery = 0.0033f;           // Of the way back to full volume in each block: most of it within 0.3 s.
constexpr size_t MostLevels = 1200;           // One minute.
constexpr size_t MostPending = 4096;

// --- playing at another speed: every frame that lies between those of the file is made out of the 16 around it ---

constexpr int Taps = 16, HalfTaps = Taps / 2, Phases = 512;

struct Kernel
{
	std::array<std::array<float, Taps>, Phases + 1> Rows; // For each place between two frames.
	std::array<float, HalfTaps * Phases + 2> Curve;       // The same as one curve, from its middle to its end.

	Kernel()
	{
		for (size_t at = 0; at < Curve.size(); ++at)
			Curve[at] = static_cast<float>(ValueAt(static_cast<double>(at) / Phases));
		for (int phase = 0; phase <= Phases; ++phase)
		{
			std::array<double, Taps> values;
			double sum = 0;
			for (int tap = 0; tap < Taps; ++tap)
			{
				const double from = std::abs(tap - (HalfTaps - 1) - static_cast<double>(phase) / Phases);
				values[static_cast<size_t>(tap)] = ValueAt(from);
				sum += values[static_cast<size_t>(tap)];
			}
			for (size_t tap = 0; tap < Taps; ++tap)
				Rows[static_cast<size_t>(phase)][tap] = static_cast<float>(values[tap] / sum);
		}
	}

private:
	static double Bessel(double x) // The zeroth of the first kind.
	{
		double sum = 1, term = 1;
		for (int at = 1; at < 40; ++at)
		{
			term *= (x / (2 * at)) * (x / (2 * at));
			sum += term;
		}
		return sum;
	}
	static double ValueAt(double from) // A sinc under a window of Kaiser's.
	{
		constexpr double Cut = 0.9, Shape = 7;
		if (from >= HalfTaps)
			return 0;
		const double angle = std::numbers::pi * Cut * from;
		const double share = from / HalfTaps;
		return (from == 0 ? Cut : Cut * std::sin(angle) / angle) * Bessel(Shape * std::sqrt(1 - share * share)) /
			   Bessel(Shape);
	}
};

const Kernel& GetKernel()
{
	static const Kernel s_Kernel;
	return s_Kernel;
}

// One frame between others at full detail. `samples` begins with the first of the frames that count.
template <size_t Channels>
void Interpolate(const float* samples, uint32_t fraction, float* target)
{
	const float place = static_cast<float>(fraction) * (Phases / 4294967296.0f);
	const size_t phase = std::min(static_cast<size_t>(place), size_t{Phases - 1});
	const float rest = place - static_cast<float>(phase);
	const std::array<float, Taps>&row = GetKernel().Rows[phase], &next = GetKernel().Rows[phase + 1];
	std::array<float, Channels> sum{};
	for (size_t tap = 0; tap < Taps; ++tap)
	{
		const float weight = row[tap] + (next[tap] - row[tap]) * rest;
		for (size_t channel = 0; channel < Channels; ++channel)
			sum[channel] += samples[tap * Channels + channel] * weight;
	}
	std::copy_n(sum.data(), Channels, target);
}

// The same when frames are left out, over so many more of them that nothing too high to be played is left.
template <size_t Channels>
void Shrink(const float* samples, int half, float scale, uint32_t fraction, float* target)
{
	const std::array<float, HalfTaps * Phases + 2>& curve = GetKernel().Curve;
	const float from = static_cast<float>(fraction) / 4294967296.0f;
	std::array<float, Channels> sum{};
	float weights = 0;
	for (int tap = 0; tap < 2 * half; ++tap)
	{
		const float place = std::abs(static_cast<float>(tap - (half - 1)) - from) / scale * Phases;
		if (place >= HalfTaps * Phases)
			continue;
		const size_t at = static_cast<size_t>(place);
		const float weight = curve[at] + (curve[at + 1] - curve[at]) * (place - static_cast<float>(at));
		weights += weight;
		for (size_t channel = 0; channel < Channels; ++channel)
			sum[channel] += samples[static_cast<size_t>(tap) * Channels + channel] * weight;
	}
	for (size_t channel = 0; channel < Channels; ++channel)
		target[channel] = sum[channel] / weights;
}

uint32_t BlocksOf(uint32_t frames, uint32_t block)
{
	return (frames + block - 1) / block;
}

uint64_t ToFixed(double step)
{
	return static_cast<uint64_t>(std::llround(std::clamp(step, 0.0001, MostStep) * static_cast<double>(s_One)));
}

} // namespace

AudioMixer::AudioMixer()
{
	GetKernel(); // Not in the middle of playing.
	m_State.Needed.fill(1);
	m_State.Voices.reserve(512);
	m_Scratch.resize((static_cast<size_t>(MostStep) * s_Block + 2 * s_LongestTaps + 2) * 2);
	m_Over.reserve(512);
	m_Taken.reserve(512);
	m_NewLevels.reserve(64);
}

AudioMixer::~AudioMixer() = default;

// --- the game ---

void AudioMixer::Submit(std::vector<MixerChange> changes)
{
	std::vector<ChangeToMake> made;
	made.reserve(changes.size());
	for (MixerChange& change : changes)
	{
		std::shared_ptr<SoundStream> stream;
		if (change.Act == MixerAct::Start && change.What->IsStreamed())
		{
			// Also those before the first one count, when it is played at another speed.
			const double from = std::max(change.From - static_cast<double>(s_LongestTaps), 0.0);
			stream = std::make_shared<SoundStream>(change.What, static_cast<uint64_t>(from), change.Loops);
			stream->Fill(8192); // So much that it can begin at once. The rest comes while it plays.
			const std::scoped_lock lock(m_StreamList);
			std::erase_if(m_Streams, [](const std::weak_ptr<SoundStream>& old) { return old.expired(); });
			m_Streams.push_back(stream);
		}
		made.push_back({std::move(change), std::move(stream)});
	}
	bool isTooMuch = false;
	{
		const std::scoped_lock lock(m_Passing);
		for (ChangeToMake& change : made)
			m_Pending.Changes.push_back(std::move(change));
		if (!m_Pending.Changes.empty())
			m_IsSounding = true;
		isTooMuch = m_Pending.Changes.size() > MostPending;
	}
	if (isTooMuch) // The speakers have not asked for anything for a long time.
	{
		const std::scoped_lock lock(m_Mixing);
		Pass(true);
	}
	Collect();
}

void AudioMixer::Advance(uint32_t frames, std::vector<float>* heard)
{
	{
		const std::scoped_lock lock(m_Mixing);
		if (m_IsLive && !m_IsHeld)
			return;
		float* target = nullptr;
		if (heard)
		{
			heard->resize(heard->size() + 2 * static_cast<size_t>(frames));
			target = heard->data() + heard->size() - 2 * static_cast<size_t>(frames);
		}
		Mix(target, frames, true);
	}
	Collect();
}

const std::deque<LevelWindow>& AudioMixer::Levels()
{
	Collect();
	return m_Levels;
}

// What is over is let go of here, because giving memory back can take long.
void AudioMixer::Collect()
{
	std::vector<Voice> over;
	std::vector<LevelWindow> levels;
	{
		const std::scoped_lock lock(m_Passing);
		over.swap(m_Pending.Over);
		levels.swap(m_Pending.Levels);
		m_Pending.Over.reserve(512);
		m_Pending.Levels.reserve(64);
	}
	m_Levels.insert(m_Levels.end(), levels.begin(), levels.end());
	while (m_Levels.size() > MostLevels)
		m_Levels.pop_front();
}

void AudioMixer::SetHeld(bool isHeld)
{
	const std::scoped_lock lock(m_Mixing);
	if (m_IsHeld == isHeld)
		return;
	m_IsHeld = isHeld;
	if (!isHeld || !m_IsLive)
	{
		m_Out = 0; // From where it comes back.
		return;
	}
	// What would have come next is played out while it gets silent. For the game it has not happened: it goes on from
	// where it was held.
	Pass(true);
	State before = m_State;
	m_IsTrying = true;
	std::vector<float> tail(2 * FadeFrames);
	Mix(tail.data(), FadeFrames, true);
	m_IsTrying = false;
	m_State = std::move(before);
	for (size_t at = 0; at < tail.size(); ++at)
		tail[at] *= m_Out * (1 - static_cast<float>(at / 2) / FadeFrames);
	m_Tail = std::move(tail);
	m_TailFrom = 0;
	m_HasTail = true;
	m_Out = 0;
}

// --- the speakers ---

void AudioMixer::SetLive(bool isLive)
{
	const std::scoped_lock lock(m_Mixing);
	m_IsLive = isLive;
	m_Out = 0;
}

void AudioMixer::AddTo(std::span<float> stereo)
{
	const std::scoped_lock lock(m_Mixing);
	if (m_IsLive && !m_IsHeld)
	{
		std::array<float, 512> part;
		for (size_t from = 0; from < stereo.size();)
		{
			const size_t size = std::min(part.size(), stereo.size() - from);
			Mix(part.data(), static_cast<uint32_t>(size / 2), false);
			const float output = m_Output.load(std::memory_order_relaxed);
			for (size_t at = 0; at + 1 < size; at += 2)
			{
				m_Out += std::clamp(output - m_Out, -1.0f / FadeFrames, 1.0f / FadeFrames);
				stereo[from + at] += part[at] * m_Out;
				stereo[from + at + 1] += part[at + 1] * m_Out;
			}
			from += size;
		}
	}
	if (m_HasTail)
	{
		const size_t size = std::min(stereo.size(), m_Tail.size() - m_TailFrom);
		for (size_t at = 0; at < size; ++at)
			stereo[at] += m_Tail[m_TailFrom + at];
		m_TailFrom += size;
		m_HasTail = m_TailFrom < m_Tail.size();
	}
}

void AudioMixer::FillStreams()
{
	std::vector<std::shared_ptr<SoundStream>> streams;
	{
		const std::scoped_lock lock(m_StreamList);
		for (const std::weak_ptr<SoundStream>& stream : m_Streams)
			if (std::shared_ptr<SoundStream> held = stream.lock())
				streams.push_back(std::move(held));
	}
	for (const std::shared_ptr<SoundStream>& stream : streams)
		if (stream->WantsMore())
			stream->Fill();
}

// --- mixing ---

// Gets what the game has sent and gives it what it will want to know. Who must not wait tries again the next time.
void AudioMixer::Pass(bool mayWait)
{
	std::unique_lock lock(m_Passing, std::defer_lock);
	if (mayWait)
		lock.lock();
	else if (!lock.try_lock())
		return;
	m_Taken.swap(m_Pending.Changes);
	for (Voice& voice : m_Over)
		m_Pending.Over.push_back(std::move(voice));
	m_Over.clear();
	if (m_Pending.Levels.size() < MostLevels)
		m_Pending.Levels.insert(m_Pending.Levels.end(), m_NewLevels.begin(), m_NewLevels.end());
	m_NewLevels.clear();
	m_IsSounding = !m_State.Voices.empty() || !m_Taken.empty();
	lock.unlock();
	for (ChangeToMake& change : m_Taken)
		Apply(change);
	m_Taken.clear();
}

void AudioMixer::Apply(ChangeToMake& made)
{
	MixerChange& change = made.Change;
	const uint32_t blocks = BlocksOf(change.Frames, s_Block);
	const auto endOf = [&change](int64_t frame, uint64_t frames)
	{
		const int64_t length = static_cast<int64_t>(frames);
		return change.Loops ? std::numeric_limits<int64_t>::max() : (frame / length + 1) * length;
	};
	if (change.Act == MixerAct::Start)
	{
		Voice voice;
		voice.Number = change.Number;
		voice.Frame = static_cast<int64_t>(change.From);
		voice.Fraction =
			static_cast<uint64_t>((change.From - static_cast<double>(voice.Frame)) * static_cast<double>(s_One));
		voice.Step = ToFixed(change.Step);
		voice.End = endOf(voice.Frame, change.What->Frames);
		voice.Group = change.Group;
		voice.GainTo = change.Gain;
		voice.GainBlocks = change.ComesOutOfSilence ? std::max(blocks, 1u) : 0;
		voice.Gain = voice.GainBlocks > 0 ? vec4(0.0f) : change.Gain;
		voice.What = std::move(change.What);
		voice.Stream = std::move(made.Stream);
		m_State.Voices.push_back(std::move(voice));
		return;
	}
	const auto found = std::ranges::find(m_State.Voices, change.Number, &Voice::Number);
	if (found == m_State.Voices.end())
		return; // It was over sooner here than there.
	if (change.Act == MixerAct::Stop)
	{
		found->FadeTo = 0;
		found->FadeBlocks = std::max(blocks, 1u);
		return;
	}
	found->GainTo = change.Gain;
	found->GainBlocks = blocks;
	if (blocks == 0)
		found->Gain = change.Gain;
	found->Step = ToFixed(change.Step);
	found->End = endOf(found->Frame, found->What->Frames);
	if (found->Stream)
		found->Stream->SetLoops(change.Loops);
}

void AudioMixer::Mix(float* stereo, uint32_t frames, bool mayRead)
{
	if (!m_IsTrying)
		Pass(mayRead);
	while (frames > 0)
	{
		if (m_State.ReadyFrom == s_Block)
			MixBlock(mayRead);
		const uint32_t count = std::min(frames, s_Block - m_State.ReadyFrom);
		if (stereo)
			stereo = std::copy_n(m_State.Ready.Samples.data() + 2 * m_State.ReadyFrom, 2 * count, stereo);
		m_State.ReadyFrom += count;
		frames -= count;
	}
	if (!m_IsTrying)
		Pass(mayRead);
}

void AudioMixer::MixBlock(bool mayRead)
{
	m_UsedBuses = 0;
	for (Voice& voice : m_State.Voices)
		MixVoice(voice, mayRead);
	if (!m_IsTrying)
		for (Voice& voice : m_State.Voices)
			if (voice.IsOver)
				m_Over.push_back(voice); // Its memory goes with this one, on the game's thread.
	std::erase_if(m_State.Voices, [](const Voice& voice) { return voice.IsOver; });

	std::copy(m_State.Coming.begin() + 1, m_State.Coming.end(), m_State.Coming.begin());
	Bus& all = m_State.Coming.back();
	all.Samples.fill(0);
	for (size_t bus = 0; bus < m_Buses.size(); ++bus)
		if (m_UsedBuses & (uint64_t{1} << bus))
			for (size_t at = 0; at < all.Samples.size(); ++at)
				all.Samples[at] += m_Buses[bus].Samples[at];
	LimitBlock();
	m_State.ReadyFrom = 0;
	if (!m_IsTrying)
		Measure(m_State.Ready);
}

void AudioMixer::MixVoice(Voice& voice, bool mayRead)
{
	const vec4 from = voice.Gain * voice.Fade;
	if (voice.GainBlocks > 0)
	{
		voice.Gain += (voice.GainTo - voice.Gain) / static_cast<float>(voice.GainBlocks);
		if (--voice.GainBlocks == 0)
			voice.Gain = voice.GainTo;
	}
	if (voice.FadeBlocks > 0)
	{
		voice.Fade += (voice.FadeTo - voice.Fade) / static_cast<float>(voice.FadeBlocks);
		if (--voice.FadeBlocks == 0)
		{
			voice.Fade = voice.FadeTo;
			voice.IsOver = voice.Fade == 0;
		}
	}
	const vec4 to = voice.Gain * voice.Fade;

	// Slower or as fast as it is, the frames around a place are enough. Faster, it has to be more of them.
	const bool isCopy = voice.Step == s_One && voice.Fraction == 0;
	const float scale = std::clamp(
		static_cast<float>(voice.Step) / static_cast<float>(s_One), 1.0f, static_cast<float>(s_LongestTaps / HalfTaps));
	const int half = isCopy ? 0 : static_cast<int>(std::ceil(scale * HalfTaps));
	const size_t channels = static_cast<size_t>(voice.What->Channels);
	const bool isHeard = from != vec4(0.0f) || to != vec4(0.0f);
	std::array<float, 2 * s_Block> made;
	const float* samples = made.data();
	if (isHeard && isCopy)
	{
		if (!Fetch(voice, voice.Frame, s_Block, mayRead, samples))
			return;
	}
	else if (isHeard)
	{
		const float* near = nullptr;
		const size_t last = static_cast<size_t>((voice.Fraction + (s_Block - 1) * voice.Step) >> 32);
		if (!Fetch(voice, voice.Frame - (half - 1), last + 2 * static_cast<size_t>(half), mayRead, near))
			return;
		for (uint32_t frame = 0; frame < s_Block; ++frame)
		{
			const uint64_t at = voice.Fraction + frame * voice.Step;
			const float* first = near + (at >> 32) * channels;
			const uint32_t fraction = static_cast<uint32_t>(at);
			if (scale == 1 && channels == 1)
				Interpolate<1>(first, fraction, made.data() + frame);
			else if (scale == 1)
				Interpolate<2>(first, fraction, made.data() + 2 * frame);
			else if (channels == 1)
				Shrink<1>(first, half, scale, fraction, made.data() + frame);
			else
				Shrink<2>(first, half, scale, fraction, made.data() + 2 * frame);
		}
	}

	const uint64_t moved = voice.Fraction + s_Block * voice.Step;
	voice.Frame += static_cast<int64_t>(moved >> 32);
	voice.Fraction = moved & (s_One - 1);
	if (voice.Frame >= voice.End && voice.Frame - voice.End >= half)
		voice.IsOver = true;
	if (voice.Stream && !m_IsTrying)
		voice.Stream->Release(static_cast<uint64_t>(std::max<int64_t>(voice.Frame - int64_t{s_LongestTaps}, 0)));
	if (!isHeard)
		return;

	const size_t busAt = static_cast<size_t>(voice.Group + 1);
	Bus& bus = m_Buses[busAt];
	if (!(m_UsedBuses & (uint64_t{1} << busAt)))
		bus.Samples.fill(0);
	m_UsedBuses |= uint64_t{1} << busAt;
	const vec4 change = to - from;
	for (uint32_t frame = 0; frame < s_Block; ++frame)
	{
		const vec4 gain = from + change * (static_cast<float>(frame) / s_Block);
		const float left = samples[frame * channels], right = channels == 2 ? samples[frame * 2 + 1] : 0;
		bus.Samples[2 * frame] += left * gain.x + right * gain.y;
		bus.Samples[2 * frame + 1] += left * gain.z + right * gain.w;
	}
}

// Finds frames of a sound, which may lie before its beginning, behind its end or across its seam. False: its file has
// not been read as far yet, so it has to wait.
bool AudioMixer::Fetch(Voice& voice, int64_t from, size_t count, bool mayRead, const float*& samples)
{
	const size_t channels = static_cast<size_t>(voice.What->Channels);
	const int64_t length = static_cast<int64_t>(voice.What->Frames), last = from + static_cast<int64_t>(count);
	assert(count * channels <= m_Scratch.size());
	if (voice.Stream)
	{
		const int64_t needed = std::min(last, voice.End);
		while (static_cast<int64_t>(voice.Stream->End()) < needed)
		{
			if (!mayRead)
				return false;
			voice.Stream->Fill();
		}
		voice.Stream->Read(from, count, m_Scratch.data());
		samples = m_Scratch.data();
		return true;
	}
	const std::vector<float>& all = voice.What->Samples;
	if (from >= 0 && last <= voice.End && from % length + static_cast<int64_t>(count) <= length)
	{
		samples = all.data() + static_cast<size_t>(from % length) * channels;
		return true;
	}
	for (int64_t at = from; at < last; ++at)
		for (size_t channel = 0; channel < channels; ++channel)
			m_Scratch[static_cast<size_t>(at - from) * channels + channel] =
				at < 0 || at >= voice.End ? 0 : all[static_cast<size_t>(at % length) * channels + channel];
	samples = m_Scratch.data();
	return true;
}

// Many sounds together can be louder than can be played, and what is simply cut off crackles. So everything is turned
// down a little before, just as far as it takes, and comes back slowly. What is not too loud is not touched.
void AudioMixer::LimitBlock()
{
	State& state = m_State;
	std::copy(state.Needed.begin() + 1, state.Needed.end(), state.Needed.begin());
	float peak = 0;
	for (const float sample : state.Coming.back().Samples)
		peak = std::max(peak, std::abs(sample));
	state.Needed.back() = peak > Ceiling ? Ceiling / peak : 1;

	const float from = state.Limit;
	float to = from + (1 - from) * Recovery;
	if (to > 0.9999f)
		to = 1;
	for (size_t ahead = 1; ahead <= state.Needed.size(); ++ahead) // On the straight way to each that lies ahead.
	{
		const float needed = std::min(state.Needed[ahead - 1], ahead < state.Needed.size() ? state.Needed[ahead] : 1);
		if (needed < to)
			to = std::min(to, from + (needed - from) / static_cast<float>(ahead));
	}
	state.Limit = to;
	state.Ready = state.Coming.front();
	if (from < 1 || to < 1)
		for (uint32_t frame = 0; frame < s_Block; ++frame)
		{
			const float gain = from + (to - from) * (static_cast<float>(frame) / s_Block);
			state.Ready.Samples[2 * frame] = std::clamp(state.Ready.Samples[2 * frame] * gain, -1.0f, 1.0f);
			state.Ready.Samples[2 * frame + 1] = std::clamp(state.Ready.Samples[2 * frame + 1] * gain, -1.0f, 1.0f);
		}
}

void AudioMixer::Measure(const Bus& all)
{
	const auto add = [](SoundLevel& level, const Bus& bus)
	{
		for (uint32_t frame = 0; frame < s_Block; ++frame)
		{
			const vec2 sample(bus.Samples[2 * frame], bus.Samples[2 * frame + 1]);
			level.Peak = glm::max(level.Peak, glm::abs(sample));
			level.Square += sample * sample;
		}
	};
	add(m_Window.All, all);
	for (size_t group = 0; group < m_Window.Groups.size(); ++group)
		if (m_UsedBuses & (uint64_t{2} << group))
			add(m_Window.Groups[group], m_Buses[group + 1]);
	m_Window.Limit = std::min(m_Window.Limit, m_State.Limit);
	static_assert(LevelWindow::Frames % s_Block == 0);
	m_WindowFrames += s_Block;
	if (m_WindowFrames < LevelWindow::Frames)
		return;

	m_Window.All.Square /= static_cast<float>(LevelWindow::Frames);
	for (SoundLevel& level : m_Window.Groups)
		level.Square /= static_cast<float>(LevelWindow::Frames);
	m_NewLevels.push_back(m_Window);
	const uint64_t number = m_Window.Number + 1;
	m_Window = {};
	m_Window.Number = number;
	m_WindowFrames = 0;
}

} // namespace Engine
