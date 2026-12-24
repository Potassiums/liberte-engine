#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Audio/AudioMixer.h"
#include "Engine/Audio/SoundDecoder.h"
#include "Engine/Audio/SoundStream.h"
#include "Engine/Core/Log.h"
#include "TemporaryFolder.h"
#include "Unit/SoundMaker.h"
#include "Unit/SoundSamples.h"

#include <random>

using namespace Engine;

TEST_SUITE_BEGIN("Sound");

namespace
{

struct Files
{
	Tests::TemporaryFolder Folder;

	Files() { Log::SetEcho(false); }

	SoundPlace Write(const char* name, const std::vector<std::byte>& bytes)
	{
		REQUIRE(WriteFile(Folder / name, bytes).IsOk());
		return {Folder / name, 0, bytes.size()};
	}
	// Imports it as the assets do.
	Result<std::shared_ptr<const Sound>> Read(
		const char* name, const std::vector<std::byte>& bytes, SoundReading reading = SoundReading::Automatic)
	{
		const SoundPlace place = Write(name, bytes);
		const SoundSettings settings{reading};
		Result<std::unique_ptr<AssetFile>> file = MakeSoundImporter().Open({place.Path, {}, &settings});
		if (!file)
			return file.GetError();
		Result<std::shared_ptr<const void>> sound = (*file)->Read(nullptr);
		if (!sound)
			return sound.GetError();
		return std::static_pointer_cast<const Sound>(sound.Take());
	}
	std::shared_ptr<const Sound> Get(
		const char* name, const std::vector<std::byte>& bytes, SoundReading reading = SoundReading::Automatic)
	{
		const auto sound = Read(name, bytes, reading);
		REQUIRE_MESSAGE(sound.IsOk(), sound.GetError().Describe());
		return *sound;
	}
	std::string Failure(
		const char* name, const std::vector<std::byte>& bytes, SoundReading reading = SoundReading::Automatic)
	{
		const auto sound = Read(name, bytes, reading);
		return sound ? "none" : sound.GetError().Message;
	}
};

struct Bench // A mixer and what comes out of it.
{
	AudioMixer Mixer;
	std::vector<float> Heard;

	// What is heard next begins with the change, if whole blocks of 32 frames were heard before.
	void Do(MixerChange change)
	{
		std::vector<MixerChange> changes;
		changes.push_back(std::move(change));
		Mixer.Submit(std::move(changes));
		Mixer.Advance(AudioMixer::Latency);
	}
	void Start(uint64_t number, std::shared_ptr<const Sound> sound, MixerChange how = {})
	{
		how.Number = number;
		how.What = std::move(sound);
		Do(std::move(how));
	}
	std::vector<float> Hear(uint32_t frames)
	{
		Heard.clear();
		Mixer.Advance(frames, &Heard);
		return Heard;
	}
	void Skip(uint32_t frames) { Mixer.Advance(frames); }
};

constexpr vec4 BothSides{1, 0, 1, 0}; // For a sound with one channel.

} // namespace

// --- files ---

TEST_CASE("WAV and FLAC say the same")
{
	Files files;
	const auto wav = files.Get("Tone.wav", Tests::FromHex(Tests::ToneWav));
	CHECK_EQ(wav->Rate, 8000);
	CHECK_EQ(wav->Channels, 1);
	REQUIRE_EQ(wav->Frames, 500);
	CHECK_FALSE(wav->IsStreamed());
	std::vector<float> tone = Tests::Tone(440, 500, 12000.0f / 32768, 8000);
	CHECK_LT(Tests::LargestDifference(wav->Samples, tone), 0.00002f);
	const auto flac = files.Get("Tone.flac", Tests::FromHex(Tests::ToneFlac));
	CHECK_EQ(flac->Rate, 8000);
	CHECK(flac->Samples == wav->Samples);
}

TEST_CASE("MP3 is read, without what its encoder has put around it")
{
	Files files;
	const auto whole = files.Get("Tone.mp3", Tests::FromHex(Tests::ToneMp3));
	CHECK_EQ(whole->Rate, 44100);
	CHECK_EQ(whole->Channels, 1);
	CHECK_EQ(whole->Frames, 11520);
	const std::span<const float> middle = std::span(whole->Samples).subspan(2000, 8820);
	CHECK_GT(Tests::Loudness(middle), 0.05f);
	CHECK_LT(Tests::Peak(middle), 1.0f);
	CHECK_EQ(Tests::Crossings(middle), doctest::Approx(1150 * 0.2).epsilon(0.05)); // In a fifth of a second.

	const auto cut = files.Get("Cut.mp3", Tests::FromHex(Tests::CutMp3));
	REQUIRE_EQ(cut->Frames, 11520 - (576 + 529) - (1000 - 529));
	const std::span<const float> same = std::span(whole->Samples).subspan(576 + 529, cut->Samples.size());
	CHECK_LT(Tests::LargestDifference(cut->Samples, same), 0.0001f);
}

TEST_CASE("A long sound is streamed and a short one held, unless its settings say something else")
{
	Files files;
	const std::vector<std::byte> brief = Tests::MakeWav(Tests::Steady(80000), 1, 8000);
	const std::vector<std::byte> lengthy = Tests::MakeWav(Tests::Steady(80001), 1, 8000);
	CHECK_FALSE(files.Get("Brief.wav", brief)->IsStreamed());
	const auto streamed = files.Get("Long.wav", lengthy);
	CHECK(streamed->IsStreamed());
	CHECK_EQ(streamed->Frames, 80001);
	CHECK_EQ(streamed->Seconds(), doctest::Approx(10.000125));
	CHECK(files.Get("Brief.wav", brief, SoundReading::Streamed)->IsStreamed());
	CHECK_FALSE(files.Get("Long.wav", lengthy, SoundReading::Held)->IsStreamed());
	CHECK_EQ(files.Failure("Endless.wav", Tests::MakeWav(Tests::Steady(301000), 1, 1000), SoundReading::Held),
		"is longer than 300 s, too long to be held in memory: set Reading to Streamed");
}

TEST_CASE("Files that are no sounds, or not whole, are told apart")
{
	Files files;
	const std::string notUnderstood = "is no sound that can be read: it has to be a WAV, FLAC or MP3 file";
	CHECK_EQ(files.Failure("Empty.wav", {}), notUnderstood);
	CHECK_EQ(files.Failure("Text.mp3", Tests::FromHex("48656c6c6f")), notUnderstood);
	CHECK_EQ(files.Failure("Silent.wav", Tests::MakeWav({})), "has no sound in it");
	CHECK_EQ(files.Failure("Slow.wav", Tests::MakeWav(Tests::Steady(10), 1, 10)),
		"has 10 samples in a second, which cannot be played: it has to be 1000 to 384000");
	// One that was cut off is as long as what is left of it.
	CHECK_EQ(files.Get("Cut.wav", Tests::MakeWav(Tests::Steady(100), 1, 8000, 4000))->Frames, 100);
	// What is no number at all is silence.
	const auto odd = files.Get("Odd.wav", Tests::MakeWav(std::vector<float>{0.5f, NAN, INFINITY, 1e20f, -0.5f}));
	CHECK(odd->Samples == std::vector<float>{0.5f, 0, 0, 16, -0.5f});
}

TEST_CASE("More than two channels become two")
{
	Files files;
	std::vector<float> samples;
	for (int frame = 0; frame < 100; ++frame)
		samples.insert(samples.end(), {0.25f, 0.5f, 0, 0, 0, 0});
	const auto sound = files.Get("Around.wav", Tests::MakeWav(samples, 6));
	CHECK_EQ(sound->Channels, 2);
	CHECK_EQ(sound->Frames, 100);
	CHECK_GT(Tests::Side(sound->Samples, 1)[50], Tests::Side(sound->Samples, 0)[50]);
	CHECK_GT(Tests::Side(sound->Samples, 0)[50], 0);
}

TEST_CASE("Damaged files do no harm")
{
	Files files;
	std::mt19937 random(5);
	const auto pick = [&](size_t count) { return random() % static_cast<uint32_t>(count); };
	const std::pair<const char*, const char*> samples[] = {{"Tone.wav", Tests::ToneWav}, {"Tone.flac", Tests::ToneFlac},
		{"Tone.mp3", Tests::ToneMp3}, {"Cut.mp3", Tests::CutMp3}};
	int read = 0;
	for (int round = 0; round < 400; ++round)
	{
		const auto& [name, hex] = samples[round % std::size(samples)];
		std::vector<std::byte> bytes = Tests::FromHex(hex);
		for (uint32_t change = pick(6) + 1; change > 0; --change)
			// Most of what can go wrong is in the first bytes.
			bytes[pick(random() % 2 ? 64 : bytes.size())] = std::byte(random());
		if (round % 3 == 0)
			bytes.resize(pick(bytes.size()));
		const auto sound = files.Read(name, bytes, round % 2 ? SoundReading::Held : SoundReading::Streamed);
		if (!sound)
			continue;
		++read;
		SoundStream stream(*sound, (*sound)->Frames / 3, true);
		stream.Fill(20000);
		std::vector<float> out(2 * 20000);
		stream.Read(0, 20000, out.data());
		CHECK_LE(Tests::Peak(out), 16.0f);
	}
	CHECK_GT(read, 50);
}

TEST_CASE("A stream says the same as the held sound, through all repetitions and from anywhere")
{
	Files files;
	std::vector<float> samples = Tests::Tone(300, 30000);
	const std::vector<std::byte> bytes = Tests::MakeWav(samples, 2);
	const auto sound = files.Get("Loop.wav", bytes, SoundReading::Streamed);
	REQUIRE_EQ(sound->Frames, 15000);
	for (const uint64_t from : {0, 14000})
	{
		SoundStream stream(sound, from, true);
		std::vector<float> part(2 * 1000);
		for (uint64_t at = from; at < 200000; at += 1000)
		{
			if (stream.WantsMore())
				stream.Fill();
			REQUIRE_GE(stream.End(), at + 1000);
			stream.Read(static_cast<int64_t>(at), 1000, part.data());
			for (size_t frame = 0; frame < 1000; ++frame)
				for (size_t side = 0; side < 2; ++side)
					REQUIRE_EQ(part[2 * frame + side], samples[((at + frame) % 15000) * 2 + side]);
			stream.Release(at + 1000);
		}
	}
	// Without repeating it ends, and goes on from its beginning when it is to repeat after all.
	SoundStream once(sound, 0, false);
	once.Fill();
	CHECK_EQ(once.End(), 15000);
	CHECK_FALSE(once.WantsMore());
	once.SetLoops(true);
	CHECK(once.WantsMore());
	once.Fill(20000);
	CHECK_EQ(once.End(), 20000);
	// The file is not held open: it can be deleted, and what cannot be read is silent.
	SoundStream gone(sound, 0, true);
	CHECK(std::filesystem::remove(sound->Place.Path));
	gone.Fill(1000);
	std::vector<float> silence(2000, 1.0f);
	gone.Read(0, 1000, silence.data());
	CHECK_EQ(Tests::Peak(silence), 0);
}

// --- the mixer ---

TEST_CASE("A sound that needs no change comes out bit for bit")
{
	Bench bench;
	std::vector<float> samples = Tests::Tone(440, 2000);
	bench.Start(1, Tests::MakeSound(samples, 2));
	std::vector<float> heard = bench.Hear(1120);
	samples.resize(2240); // It ends after 1000 frames, and then there is silence.
	CHECK(heard == samples);
	CHECK_FALSE(bench.Mixer.IsSounding());

	bench.Start(2, Tests::MakeSound({0.1f, 0.2f, 0.3f}), {.Gain = BothSides});
	heard = bench.Hear(4);
	CHECK(heard == std::vector<float>{0.1f, 0.1f, 0.2f, 0.2f, 0.3f, 0.3f, 0, 0});
}

TEST_CASE("How it is cut into pieces makes no difference, and neither does whether it is streamed")
{
	Files files;
	std::vector<float> samples = Tests::Tone(200, 24000);
	const auto held = files.Get("A.wav", Tests::MakeWav(samples, 2, 44100), SoundReading::Held);
	const auto streamed = files.Get("B.wav", Tests::MakeWav(samples, 2, 44100), SoundReading::Streamed);
	const auto play = [&](const std::shared_ptr<const Sound>& sound, uint32_t piece)
	{
		Bench bench;
		bench.Start(
			1, sound, {.Gain = {0.5f, 0.1f, 0.2f, 0.6f}, .Step = 44100.0 / 48000 * 1.3, .Loops = true, .From = 100});
		std::vector<float> heard;
		while (heard.size() < 2 * 48000)
		{
			const std::vector<float> more = bench.Hear(piece);
			heard.insert(heard.end(), more.begin(), more.end());
		}
		heard.resize(2 * 48000);
		return heard;
	};
	const std::vector<float> first = play(held, 800);
	CHECK_GT(Tests::Loudness(first), 0.05f);
	CHECK(play(held, 800) == first);
	CHECK(play(held, 7) == first);
	CHECK(play(held, 48000) == first);
	CHECK(play(streamed, 333) == first);
}

TEST_CASE("Volumes change without a click")
{
	Bench bench;
	bench.Start(1, Tests::MakeSound(Tests::Steady(48000)), {.Gain = BothSides});
	CHECK_EQ(Tests::Side(bench.Hear(1), 0).front(), 0.5f); // It is there at once.
	bench.Skip(31);
	bench.Do({.Act = MixerAct::Set, .Number = 1, .Frames = 800, .Gain = {0.5f, 0, 0, 0}});
	std::vector<float> heard = bench.Hear(1000);
	std::vector<float> left = Tests::Side(heard, 0), right = Tests::Side(heard, 1);
	CHECK_LT(Tests::LargestStep(left), 0.0004f);
	CHECK_LT(Tests::LargestStep(right), 0.0007f);
	CHECK_EQ(left[400], doctest::Approx(0.375f).epsilon(0.01));
	CHECK_EQ(left.back(), 0.25f);
	CHECK_EQ(right.back(), 0);
	bench.Do({.Act = MixerAct::Stop, .Number = 1, .Frames = AudioMixer::FadeFrames});
	left = Tests::Side(bench.Hear(600), 0);
	CHECK_LT(Tests::LargestStep(left), 0.0006f);
	CHECK_EQ(left[480 + 32], 0);
	CHECK_FALSE(bench.Mixer.IsSounding());

	bench.Start(
		2, Tests::MakeSound(Tests::Steady(48000)), {.Frames = 240, .Gain = BothSides, .ComesOutOfSilence = true});
	left = Tests::Side(bench.Hear(400), 0);
	CHECK_EQ(left.front(), 0);
	CHECK_LT(Tests::LargestStep(left), 0.0025f);
	CHECK_EQ(left.back(), 0.5f);
}

TEST_CASE("A loop has no seam")
{
	// 300 Hz fits into 4800 frames exactly, so the loop has to be the same as a tone that never ends.
	Bench bench;
	const auto sound = Tests::MakeSound(Tests::Tone(300, 4800));
	bench.Start(1, sound, {.Gain = BothSides, .Loops = true});
	CHECK_LT(Tests::LargestDifference(Tests::Side(bench.Hear(20000), 0), Tests::Tone(300, 20000)), 0.00001f);
	// Also when it is played at another speed, where each frame is made of those on both sides of the seam.
	Bench other;
	other.Start(1, sound, {.Gain = BothSides, .Step = 0.9, .Loops = true});
	const std::vector<float> heard = Tests::Side(other.Hear(20000), 0), tone = Tests::Tone(270, 20000);
	CHECK_LT(Tests::LargestDifference(std::span(heard).subspan(20), std::span(tone).subspan(20)), 0.0002f);
	// When it is not to repeat any more, it ends with this time.
	bench.Do({.Act = MixerAct::Set, .Number = 1, .Gain = BothSides, .Loops = false});
	const std::vector<float> rest = Tests::Side(bench.Hear(4800), 0);
	CHECK_GT(Tests::Peak(std::span(rest).first(4000)), 0.4f);
	CHECK_EQ(Tests::Peak(std::span(rest).last(799)), 0);
}

TEST_CASE("Another speed changes how high it is and nothing else")
{
	const auto play = [](double cycles, int rate, double pitch)
	{
		Bench bench;
		bench.Start(1, Tests::MakeSound(Tests::Tone(cycles, static_cast<size_t>(rate), 0.5f, rate), 1, rate),
			{.Gain = BothSides, .Step = static_cast<double>(rate) / 48000 * pitch, .Loops = true});
		bench.Skip(100);
		return Tests::Side(bench.Hear(9600), 0);
	};
	const auto differs = [&](double cycles, int rate, double pitch)
	{
		std::vector<float> tone = Tests::Tone(cycles * pitch, 9700);
		tone.erase(tone.begin(), tone.begin() + 100);
		return Tests::LargestDifference(play(cycles, rate, pitch), tone);
	};
	CHECK_LT(differs(1000, 44100, 1), 0.0005f); // 60 dB below the tone.
	CHECK_LT(differs(5000, 44100, 1), 0.0005f);
	CHECK_LT(differs(1000, 22050, 1), 0.0005f);
	CHECK_LT(differs(440, 48000, 0.5), 0.0005f);
	CHECK_LT(differs(440, 48000, 2), 0.0005f);
	CHECK_LT(differs(1000, 96000, 1), 0.0005f);
	// What would become too high to be played is left out. Without care it would come back as another, lower tone.
	CHECK_LT(Tests::Peak(play(15000, 48000, 2)), 0.002f);
	CHECK_LT(Tests::Peak(play(30000, 96000, 1)), 0.002f);
	CHECK_LT(Tests::Peak(play(9000, 48000, 7)), 0.002f);
	CHECK_LT(Tests::Peak(play(100, 384000, 16)), 0.6f); // As fast as can be asked for.
}

TEST_CASE("Too much at once is turned down before it crackles, and nothing else is")
{
	Bench bench;
	const auto sound = Tests::MakeSound(Tests::Tone(300, 48000, 0.9f));
	bench.Start(1, sound, {.Gain = BothSides, .Loops = true});
	std::vector<float> before = Tests::Side(bench.Hear(4800), 0);
	CHECK_LT(Tests::LargestDifference(before, Tests::Tone(300, 4800, 0.9f)), 0.00001f);

	const auto thunder = Tests::MakeSound(Tests::Tone(300, 9600, 0.9f));
	std::vector<MixerChange> changes;
	for (uint64_t number = 2; number < 7; ++number)
		changes.push_back({.Number = number, .Gain = BothSides, .What = thunder});
	bench.Mixer.Submit(std::move(changes));
	const std::vector<float> loud = Tests::Side(bench.Hear(9600), 0);
	CHECK_LE(Tests::Peak(loud), 0.981f);
	CHECK_GT(Tests::Peak(loud), 0.8f);
	// A tone that is only made softer has no steps larger than its own.
	CHECK_LT(Tests::LargestStep(loud), 0.05f);
	REQUIRE_FALSE(bench.Mixer.Levels().empty());
	CHECK_LT(bench.Mixer.Levels().back().Limit, 0.25f);

	bench.Skip(4 * 48000);
	std::vector<float> after = bench.Hear(4800);
	CHECK_EQ(Tests::Peak(after), doctest::Approx(0.9f).epsilon(0.001));
	CHECK_EQ(bench.Mixer.Levels().back().Limit, 1);
}

TEST_CASE("What is mixed is measured, all together and by its groups")
{
	AudioMixer mixer;
	std::vector<MixerChange> changes;
	changes.push_back({.Number = 1,
		.Gain = {1, 0, 0, 0},
		.Loops = true,
		.What = Tests::MakeSound(Tests::Tone(300, 4800)),
		.Group = 0});
	changes.push_back({.Number = 2,
		.Gain = {0, 0, 0.5f, 0},
		.Loops = true,
		.What = Tests::MakeSound(Tests::Steady(4800)),
		.Group = 2});
	changes.push_back(
		{.Number = 3, .Gain = {0, 0, 0.5f, 0}, .Loops = true, .What = Tests::MakeSound(Tests::Steady(4800))});
	mixer.Submit(std::move(changes));
	mixer.Advance(48000);
	const std::deque<LevelWindow>& levels = mixer.Levels();
	REQUIRE_EQ(levels.size(), 20);
	const LevelWindow& level = levels.back();
	CHECK_EQ(level.Number, 19);
	CHECK_EQ(level.Groups[0].Peak.x, doctest::Approx(0.5f));
	CHECK_EQ(level.Groups[0].Square.x, doctest::Approx(0.125f)); // Half of its peak's square, as of every sine.
	CHECK_EQ(level.Groups[0].Peak.y, 0);
	CHECK_EQ(level.Groups[1].Peak.x, 0);
	CHECK_EQ(level.Groups[2].Square.y, doctest::Approx(0.0625f));
	CHECK_EQ(level.All.Peak.x, doctest::Approx(0.5f));
	CHECK_EQ(level.All.Peak.y, doctest::Approx(0.5f));
	CHECK_EQ(level.Limit, 1);
	mixer.Advance(2 * 60 * 48000);
	CHECK_EQ(mixer.Levels().size(), 1200); // A minute.
}

TEST_CASE("For speakers it fades when it is held, and goes on where it was")
{
	AudioMixer mixer;
	mixer.SetLive(true);
	std::vector<MixerChange> changes;
	changes.push_back({.Number = 1, .Gain = BothSides, .What = Tests::MakeSound(Tests::Steady(4000))});
	mixer.Submit(std::move(changes));
	CHECK(mixer.WantsToBeHeard());
	const auto hear = [&](size_t frames)
	{
		std::vector<float> stereo(2 * frames);
		mixer.AddTo(stereo);
		return Tests::Side(stereo, 0);
	};
	hear(200); // It begins at full volume, as steady as it is.
	std::vector<float> all = hear(800);
	CHECK_EQ(all.back(), 0.5f);
	mixer.Advance(5000); // Nothing: the speakers do it.
	mixer.SetHeld(true);
	CHECK(mixer.HasTail());
	std::vector<float> part = hear(1000);
	CHECK_EQ(part[700], 0);
	CHECK_FALSE(mixer.HasTail());
	CHECK_FALSE(mixer.WantsToBeHeard());
	all.insert(all.end(), part.begin(), part.end());
	mixer.SetHeld(false);
	part = hear(2000);
	CHECK_EQ(part[1000], 0.5f);
	all.insert(all.end(), part.begin(), part.end());
	CHECK_LT(Tests::LargestStep(all), 0.0021f);
	CHECK(mixer.IsSounding());
	// 3000 frames were mixed for good, so 1000 and the latency are left. What was only played while it faded does not
	// count.
	part = hear(2000);
	CHECK_EQ(part[1100], 0.5f);
	CHECK_EQ(part[1200], 0);

	// Switched off by whoever sits there, it is silent but still measured.
	changes.clear();
	changes.push_back({.Number = 2, .Gain = BothSides, .Loops = true, .What = Tests::MakeSound(Tests::Steady(4000))});
	mixer.Submit(std::move(changes));
	mixer.SetOutput(0);
	hear(1000);
	CHECK_EQ(Tests::Peak(hear(4800)), 0);
	CHECK_EQ(mixer.Levels().back().All.Peak.x, 0.5f);
}

TEST_SUITE_END();
