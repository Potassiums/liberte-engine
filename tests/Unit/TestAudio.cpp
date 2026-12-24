#include "Engine/Audio/AudioWorld.h"
#include "Engine/Audio/Speakers.h"
#include "Engine/Core/Log.h"
#include "Engine/Game/EngineTypes.h"
#include "Engine/Game/Simulation.h"
#include "Engine/Physics/PhysicsComponents.h"
#include "Engine/Render/Components.h"
#include "Engine/World/Scene.h"
#include "Engine/World/Transform.h"
#include "TemporaryFolder.h"
#include "Unit/SoundMaker.h"

#include <algorithm>
#include <chrono>
#include <complex>
#include <thread>

using namespace Engine;

TEST_SUITE_BEGIN("Audio");

namespace
{

constexpr float Middle = 0.70710678f; // Of a sound straight ahead, on each side.

// A scene with sounds in it, and what is heard when it is played.
struct Stage
{
	Tests::TemporaryFolder Folder;
	ComponentRegistry Components;
	AssetDatabase Assets;
	World Scene{Components};
	ProjectSettings Settings;
	std::unique_ptr<Simulation> Game;
	std::vector<float> Heard;

	Stage()
	{
		Log::SetEcho(false);
		AddEngineComponents(Components);
		Write("Steady.wav", Tests::MakeWav(Tests::Steady(48000 * 2)));                        // 2 s.
		Write("Brief.wav", Tests::MakeWav(Tests::Steady(4800)));                              // 0.1 s: six steps.
		Write("Loop.wav", Tests::MakeWav(Tests::Tone(300, 4800)));                            // Goes on without a seam.
		Write("Music.wav", Tests::MakeWav(Tests::Tone(100, 2 * 48000 * 15), 2));              // 15 s: streamed.
		Write("Sides.wav", Tests::MakeWav(std::vector<float>{0.4f, 0, 0.4f, 0, 0.4f, 0}, 2)); // On the left only.
		REQUIRE(Assets.Open(Folder.Path()).empty());
	}
	void Write(const char* name, const std::vector<std::byte>& bytes)
	{
		REQUIRE(WriteFile(Folder / name, bytes).IsOk());
	}
	AssetId Find(std::string_view name)
	{
		for (const AssetEntry* entry : Assets.All())
			if (entry->Kind == "Sound" && entry->Name == name)
				return entry->Id;
		FAIL("no such sound");
		return {};
	}
	Entity Put(const char* name, const vec3& at, const quat& rotation = {1, 0, 0, 0})
	{
		const Entity entity = Scene.Create(name);
		Scene.Add(entity, Transform{.Position = at, .Rotation = rotation});
		return entity;
	}
	Entity PutSound(const char* sound, const vec3& at, SoundSource source = {})
	{
		const Entity entity = Put(sound, at);
		source.Sound = Find(sound);
		Scene.Add(entity, std::move(source));
		return entity;
	}
	void Play()
	{
		Game = std::make_unique<Simulation>(Scene.Copy(), Assets, Settings, MakeEngineSystems());
		Audio().RecordInto(&Heard);
	}
	AudioWorld& Audio() { return Game->Audio(); }
	World& Playing() { return const_cast<World&>(Game->Content()); } // As a system would change it.
	Entity Thing(Entity ofScene) { return Game->Content().Find(Scene.IdOf(ofScene)); }
	SoundSource& Source(Entity ofScene) { return *Playing().TryGet<SoundSource>(Thing(ofScene)); }
	std::vector<float> Steps(int count) // What is heard during these.
	{
		Heard.clear();
		for (int step = 0; step < count; ++step)
			Game->Step();
		return Heard;
	}
	vec2 Loudness(int steps = 1)
	{
		std::vector<float> heard = Steps(steps);
		heard.erase(heard.begin(), heard.begin() + 2 * AudioMixer::Latency); // Of the steps before.
		return {Tests::Loudness(Tests::Side(heard, 0)), Tests::Loudness(Tests::Side(heard, 1))};
	}
};

quat Turn(float degrees) // To the left, seen from above.
{
	return glm::angleAxis(glm::radians(degrees), vec3(0, 1, 0));
}

#define CHECK_SIDES(sides, left, right)                                                                                \
	do                                                                                                                 \
	{                                                                                                                  \
		const vec2 found = (sides);                                                                                    \
		CHECK_EQ(found.x, doctest::Approx(left).epsilon(0.002));                                                       \
		CHECK_EQ(found.y, doctest::Approx(right).epsilon(0.002));                                                      \
	} while (false)

} // namespace

TEST_CASE("A sound gets weaker with its distance")
{
	for (const SoundFalloff falloff : {SoundFalloff::Natural, SoundFalloff::Linear})
	{
		CHECK_EQ(FalloffAt(0, 1, 30, falloff), 1);
		CHECK_EQ(FalloffAt(1, 1, 30, falloff), 1);
		CHECK_EQ(FalloffAt(30, 1, 30, falloff), 0);
		CHECK_EQ(FalloffAt(1000, 1, 30, falloff), 0);
		CHECK_EQ(FalloffAt(NAN, 1, 30, falloff), 1);
		float last = 1;
		for (float distance = 1; distance <= 30; distance += 0.25f)
		{
			const float here = FalloffAt(distance, 1, 30, falloff);
			CHECK_LE(here, last);
			CHECK_LT(last - here, 0.21f); // Nowhere all at once.
			last = here;
		}
	}
	CHECK_EQ(FalloffAt(2, 1, 1000, SoundFalloff::Natural), doctest::Approx(0.5f));
	CHECK_EQ(FalloffAt(10, 1, 1000, SoundFalloff::Natural), doctest::Approx(0.1f));
	CHECK_EQ(FalloffAt(15.5f, 1, 30, SoundFalloff::Linear), doctest::Approx(0.5f));
}

TEST_CASE("What cannot be is refused with a reason")
{
	const auto refused = [](const auto& value)
	{
		const auto read = FromJson<std::remove_cvref_t<decltype(value)>>(ToJson(value), "value");
		return read ? "" : read.GetError().Message;
	};
	CHECK_EQ(refused(SoundSource{.Near = 5, .Far = 5}), "value: Far (5 m) has to be more than Near (5 m)");
	CHECK_EQ(refused(AudioSettings{}), "");
	CHECK_EQ(refused(AudioSettings{.Groups = {{"Music"}, {"Music"}}}), "value: two Groups are named \"Music\"");
	CHECK_EQ(refused(AudioSettings{.Groups = {{""}}}), "value: Groups[0] needs a Name");
	CHECK_EQ(refused(ProjectSettings{.Name = "A", .Audio = {.Groups = {{"Master"}}}}),
		"value.Audio: no group can be named \"Master\": that is everything together, whose volume is Volume");
	CHECK_EQ(refused(AudioSettings{.Groups = std::vector<SoundGroup>(33, {"A"})}),
		"value: there can be 32 Groups at most, not 33");
}

TEST_CASE("A sound in space is heard from where it is, by the camera")
{
	Stage stage;
	stage.Scene.Add(stage.Put("Camera", {0, 0, 0}), Camera{});
	const Entity source = stage.PutSound("Steady", {0, 0, -1});
	stage.Play();
	CHECK_SIDES(stage.Loudness(), 0.5f * Middle, 0.5f * Middle);
	const auto at = [&](const vec3& place)
	{
		stage.Playing().TryGet<Transform>(stage.Thing(source))->Position = place;
		stage.Steps(1); // It goes there during this one.
		return stage.Loudness();
	};
	const float ahead = 0.5f * FalloffAt(4, 1, 30, SoundFalloff::Natural);
	CHECK_SIDES(at({0, 0, -4}), ahead * Middle, ahead * Middle);
	CHECK_SIDES(at({0, 0, 4}), ahead * Middle, ahead * Middle); // Behind it is the same.
	const vec2 right = at({4, 0, 0}), left = at({-4, 0, 0});
	CHECK_GT(right.y, right.x * 10);
	CHECK_EQ(left.x, doctest::Approx(right.y).epsilon(0.002));
	CHECK_EQ(left.y, doctest::Approx(right.x).epsilon(0.01));
	CHECK_EQ(glm::length(right), doctest::Approx(ahead).epsilon(0.002)); // As strong, wherever it comes from.
	CHECK_SIDES(at({0, 0, -31}), 0, 0);
	CHECK_SIDES(at({0, 0, 0}), 0.5f * Middle, 0.5f * Middle);
	// When whoever listens turns to the left, what was ahead is on the right.
	stage.Playing()
		.TryGet<Transform>(stage.Thing(stage.Scene.Find(stage.Scene.IdOf(stage.Scene.ChildrenOf(Entity::None)[0]))))
		->Rotation = Turn(90);
	const vec2 turned = at({0, 0, -4});
	CHECK_GT(turned.y, turned.x * 10);
}

TEST_CASE("Passing by, a sound goes from one side to the other without a click")
{
	Stage stage;
	stage.Scene.Add(stage.Put("Camera", {0, 0, 0}), Camera{});
	const Entity source = stage.PutSound("Steady", {-10, 0, 0.0f});
	stage.Play();
	std::vector<float> all;
	for (int step = 0; step <= 100; ++step)
	{
		// 12 m/s, straight through the head.
		stage.Playing().TryGet<Transform>(stage.Thing(source))->Position.x = -10 + 0.2f * static_cast<float>(step);
		const std::vector<float> heard = stage.Steps(1);
		all.insert(all.end(), heard.begin(), heard.end());
	}
	all.erase(all.begin(), all.begin() + 2 * AudioMixer::Latency); // Before it begins.
	const std::vector<float> left = Tests::Side(all, 0), right = Tests::Side(all, 1);
	CHECK_LT(Tests::LargestStep(left), 0.0003f);
	CHECK_LT(Tests::LargestStep(right), 0.0003f);
	CHECK_GT(left[10000], right[10000]);
	CHECK_LT(left[70000], right[70000]);
	CHECK_EQ(left[40800], doctest::Approx(right[40800]).epsilon(0.02));
}

TEST_CASE("A listener is heard from in place of the camera")
{
	Stage stage;
	stage.Scene.Add(stage.Put("Camera", {0, 50, 0}), Camera{});
	const Entity body = stage.Put("Body", {0, 0, 0});
	stage.PutSound("Steady", {0, 0, -1});
	stage.Play();
	CHECK_SIDES(stage.Loudness(), 0, 0);
	CHECK(stage.Audio().Listener().At == stage.Thing(stage.Scene.ChildrenOf(Entity::None)[0]));
	stage.Scene.Add(body, SoundListener{});
	stage.Play();
	CHECK_SIDES(stage.Loudness(), 0.5f * Middle, 0.5f * Middle);
	CHECK(stage.Audio().Listener().At == stage.Thing(body));
	// Of several, the first in the outliner.
	stage.Scene.Add(stage.Put("Second", {0, 0, 20}), SoundListener{});
	stage.Play();
	CHECK_SIDES(stage.Loudness(), 0.5f * Middle, 0.5f * Middle);
}

TEST_CASE("In a flat game only what can be seen of the distance counts")
{
	Stage stage;
	stage.Scene.Add(stage.Put("Camera", {0, 0, 10}), Camera{.Kind = Projection::Orthographic});
	const Entity source = stage.PutSound("Steady", {0, 0, 0});
	SUBCASE("because its camera looks straight at it") {}
	SUBCASE("because it says so")
	{
		stage.Scene.TryGet<Camera>(stage.Scene.ChildrenOf(Entity::None)[0])->Kind = Projection::Perspective;
		stage.Scene.Add(stage.Scene.Create("Rules"), PhysicsRules{.IsFlat = true});
	}
	stage.Play();
	CHECK_SIDES(stage.Loudness(), 0.5f * Middle, 0.5f * Middle);
	CHECK(stage.Audio().Listener().IsFlat);
	stage.Playing().TryGet<Transform>(stage.Thing(source))->Position = {3, 0, -5};
	stage.Steps(1);
	const vec2 right = stage.Loudness();
	CHECK_GT(right.y, right.x * 5);
	CHECK_EQ(glm::length(right), doctest::Approx(0.5f * FalloffAt(3, 1, 30, SoundFalloff::Natural)).epsilon(0.002));
}

TEST_CASE("A sound that is not in space is the same everywhere, with both its sides")
{
	Stage stage; // There is not even a camera.
	stage.PutSound("Steady", {500, 0, 0}, {.Volume = 0.5f, .IsInSpace = false});
	stage.Play();
	CHECK_SIDES(stage.Loudness(), 0.25f, 0.25f);
	stage.Scene.Destroy(stage.Scene.ChildrenOf(Entity::None)[0]);
	stage.PutSound("Sides", {0, 0, 0}, {.Loops = true, .IsInSpace = false});
	stage.Play();
	CHECK_SIDES(stage.Loudness(), 0.4f, 0);
	// In space it is a single thing in one place, however wide it was recorded.
	stage.Source(stage.Scene.ChildrenOf(Entity::None)[0]).IsInSpace = true;
	stage.Steps(1);
	CHECK_SIDES(stage.Loudness(), 0.2f * Middle, 0.2f * Middle);
}

TEST_CASE("A source says when it is over, and plays again when it is asked to")
{
	Stage stage;
	const Entity source = stage.PutSound("Brief", {0, 0, 0}, {.IsInSpace = false});
	stage.Play();
	CHECK_SIDES(stage.Loudness(5), 0.5f, 0.5f);
	CHECK(stage.Source(source).IsPlaying);
	CHECK_EQ(stage.Source(source).Seconds, doctest::Approx(5.0 / 60));
	stage.Steps(1);
	CHECK_FALSE(stage.Source(source).IsPlaying);
	CHECK_EQ(stage.Source(source).Seconds, 0);
	REQUIRE_EQ(stage.Audio().Events().size(), 1);
	CHECK(stage.Audio().Events()[0].Kind == SoundEventKind::Ends);
	CHECK_SIDES(stage.Loudness(3), 0, 0);

	stage.Source(source).IsPlaying = true;
	CHECK_SIDES(stage.Loudness(3), 0.5f, 0.5f);
	stage.Source(source).Play(); // From the beginning, although it is not over.
	stage.Steps(1);
	CHECK_EQ(stage.Source(source).Seconds, doctest::Approx(1.0 / 60));
	stage.Steps(4);
	CHECK(stage.Source(source).IsPlaying);
	stage.Source(source).IsPlaying = false;
	const std::vector<float> end = Tests::Side(stage.Steps(2), 0);
	CHECK_LT(Tests::LargestStep(end), 0.0015f); // It does not click.
	CHECK_EQ(end[AudioMixer::Latency + AudioMixer::FadeFrames], 0);

	// Started in the middle, and repeated for as long as it is wanted.
	SoundSource& played = stage.Source(source);
	played.Loops = true;
	played.Start = 0.05f;
	played.Play();
	stage.Steps(1);
	CHECK_EQ(stage.Source(source).Seconds, doctest::Approx(0.05 + 1.0 / 60));
	stage.Steps(600);
	CHECK(stage.Source(source).IsPlaying);
	CHECK_EQ(stage.Source(source).Seconds, doctest::Approx(0.05 + 1.0 / 60)); // 600 steps are 100 times all of it.
	stage.Source(source).Loops = false;
	stage.Steps(3);
	CHECK_FALSE(stage.Source(source).IsPlaying);
}

TEST_CASE("Sounds come and go as slowly as they are told to")
{
	Stage stage;
	const Entity source = stage.PutSound("Steady", {0, 0, 0}, {.IsInSpace = false, .FadeSeconds = 0.5f});
	stage.Play();
	std::vector<float> heard = Tests::Side(stage.Steps(60), 0);
	CHECK_LT(Tests::LargestStep(heard), 0.0001f);
	CHECK_EQ(heard[12000], doctest::Approx(0.25f).epsilon(0.01));
	CHECK_EQ(heard[30000], 0.5f);
	stage.Source(source).IsPlaying = false;
	heard = Tests::Side(stage.Steps(40), 0);
	CHECK_LT(Tests::LargestStep(heard), 0.0001f);
	CHECK_EQ(heard[12000], doctest::Approx(0.25f).epsilon(0.01));
	CHECK_EQ(heard[30000], 0);
	CHECK(stage.Audio().Playing().empty());

	// From one sound into another: both are there for a while.
	stage.Source(source).IsPlaying = true;
	stage.Steps(40);
	stage.Source(source).Sound = stage.Find("Loop");
	stage.Source(source).Loops = true;
	stage.Steps(10);
	CHECK_EQ(stage.Audio().Playing().size(), 2);
	stage.Steps(21);
	REQUIRE_EQ(stage.Audio().Playing().size(), 1);
	CHECK(stage.Audio().Playing()[0].Sound == stage.Find("Loop"));
}

TEST_CASE("An entity that is taken away takes its sound with it, without a click")
{
	Stage stage;
	const Entity whole = stage.PutSound("Steady", {0, 0, 0}, {.IsInSpace = false});
	const Entity part = stage.PutSound("Steady", {0, 0, 0}, {.Volume = 0.5f, .IsInSpace = false});
	stage.Play();
	CHECK_SIDES(stage.Loudness(), 0.75f, 0.75f);
	stage.Playing().Destroy(stage.Thing(whole));
	std::vector<float> heard = Tests::Side(stage.Steps(2), 0);
	CHECK_LT(Tests::LargestStep(heard), 0.0015f);
	CHECK_EQ(heard.back(), 0.25f);
	stage.Playing().Remove<SoundSource>(stage.Thing(part));
	heard = Tests::Side(stage.Steps(2), 0);
	CHECK_LT(Tests::LargestStep(heard), 0.0015f);
	CHECK_EQ(heard.back(), 0);
	CHECK(stage.Audio().Playing().empty());
}

TEST_CASE("A sound can be played once, at a place or without one")
{
	Stage stage;
	stage.Scene.Add(stage.Put("Camera", {0, 0, 0}), Camera{});
	stage.Play();
	AudioWorld& audio = stage.Audio();
	const SoundHandle flat = audio.Play({.Sound = stage.Find("Brief"), .Volume = 0.8f});
	REQUIRE(flat);
	CHECK(audio.IsPlaying(flat));
	CHECK_SIDES(stage.Loudness(), 0.4f, 0.4f);
	CHECK_EQ(audio.SecondsOf(flat), doctest::Approx(1.0 / 60));
	stage.Steps(5);
	CHECK_FALSE(audio.IsPlaying(flat));
	CHECK_EQ(audio.SecondsOf(flat), 0);

	const SoundHandle near = audio.Play({.Sound = stage.Find("Steady"), .At = vec3(-5, 0, 0)});
	vec2 sides = stage.Loudness();
	CHECK_GT(sides.x, sides.y * 5);
	audio.Move(near, {5, 0, 0});
	stage.Steps(1);
	sides = stage.Loudness();
	CHECK_GT(sides.y, sides.x * 5);
	audio.SetVolume(near, 0, 0.1f);
	stage.Steps(3);
	CHECK_EQ(
		audio.Playing()[0].Volume, doctest::Approx(0.5f * FalloffAt(5, 1, 30, SoundFalloff::Natural)).epsilon(0.01));
	stage.Steps(4);
	CHECK_SIDES(stage.Loudness(), 0, 0);
	CHECK(audio.IsPlaying(near)); // Unheard, but it is not over.
	CHECK_FALSE(audio.Playing()[0].IsHeard);
	const float before = audio.SecondsOf(near);
	audio.SetPitch(near, 2);
	stage.Steps(6);
	CHECK_EQ(audio.SecondsOf(near) - before, doctest::Approx(0.2f));
	audio.Stop(near, 0.1f);
	CHECK(audio.IsPlaying(near));
	stage.Steps(7);
	CHECK_FALSE(audio.IsPlaying(near));
	audio.Stop(near); // Nothing happens with one that is over.
	audio.SetVolume(near, 1);

	// What a game asks for by mistake does no harm.
	const uint64_t line = Log::LastNumber();
	CHECK_FALSE(audio.Play({.Sound = {1234}}));
	CHECK_FALSE(audio.Play({}));
	CHECK(audio.Play({.Sound = stage.Find("Loop"),
		.At = vec3(NAN),
		.Group = "Nonsense",
		.Volume = NAN,
		.Pitch = -5,
		.Near = 3,
		.Far = -1,
		.FadeSeconds = NAN,
		.Start = 1e30f}));
	for (const float sample : stage.Steps(5))
		REQUIRE(std::isfinite(sample));
	const std::vector<LogEntry> said = Log::ReadAfter(line);
	REQUIRE_EQ(said.size(), 3);
	CHECK(said[0].Message.starts_with("A sound cannot be played: "));
	CHECK_EQ(said[2].Message.substr(0, 37), "There is no volume group \"Nonsense\" i");
}

TEST_CASE("Volume groups are changed while the game runs")
{
	Stage stage;
	stage.Settings.Audio.Volume = 0.8f;
	stage.Settings.Audio.Groups[0].Volume = 0.5f;
	stage.PutSound("Steady", {0, 0, 0}, {.Group = "Music", .IsInSpace = false});
	stage.PutSound("Steady", {0, 0, 0}, {.Volume = 0.5f, .Group = "Effects", .IsInSpace = false});
	stage.Play();
	AudioWorld& audio = stage.Audio();
	CHECK_SIDES(stage.Loudness(), (0.25f + 0.25f) * 0.8f, (0.25f + 0.25f) * 0.8f);
	audio.SetGroupVolume("Music", 0, 0.5f);
	std::vector<float> heard = Tests::Side(stage.Steps(15), 0);
	CHECK_LT(Tests::LargestStep(heard), 0.0001f);
	CHECK_EQ(audio.GroupVolume("Music"), doctest::Approx(0.25f));
	stage.Steps(16);
	CHECK_EQ(audio.GroupVolume("Music"), 0);
	CHECK_SIDES(stage.Loudness(), 0.2f, 0.2f);
	audio.SetGroupVolume("Master", 0.4f);
	stage.Steps(1);
	CHECK_SIDES(stage.Loudness(), 0.1f, 0.1f);
	const std::vector<SoundGroup> groups = audio.Groups();
	REQUIRE_EQ(groups.size(), 4);
	CHECK_EQ(groups[0].Name, "Master");
	CHECK_EQ(groups[0].Volume, 0.4f);
	CHECK_EQ(groups[2].Name, "Effects");
	// The next game begins with what the project says.
	stage.Play();
	CHECK_EQ(stage.Audio().GroupVolume("Music"), 0.5f);
}

TEST_CASE("Of too many sounds the least important are left out, and come back")
{
	Stage stage;
	stage.Settings.Audio.MostSounds = 3;
	stage.Play();
	AudioWorld& audio = stage.Audio();
	const AssetId sound = stage.Find("Steady");
	std::vector<SoundHandle> played;
	for (const float volume : {0.1f, 0.2f, 0.3f, 0.4f})
		played.push_back(audio.Play({.Sound = sound, .Volume = volume}));
	const auto heard = [&]
	{
		std::string out;
		for (const PlayingSound& playing : audio.Playing())
			out += playing.IsHeard ? 'x' : playing.IsLeftOut ? '-' : ' ';
		return out;
	};
	CHECK_SIDES(stage.Loudness(), 0.45f, 0.45f);
	CHECK_EQ(heard(), "-xxx");
	const SoundHandle important = audio.Play({.Sound = sound, .Volume = 0.05f, .Priority = 1});
	std::vector<float> change = Tests::Side(stage.Steps(2), 0);
	CHECK_EQ(heard(), "--xxx");
	CHECK_LT(Tests::LargestStep(change), 0.03f);
	CHECK_SIDES(stage.Loudness(), 0.375f, 0.375f);
	audio.Stop(played[3]);
	change = Tests::Side(stage.Steps(3), 0);
	CHECK_EQ(heard(), "-xxx");
	CHECK_LT(Tests::LargestStep(change), 0.002f);
	CHECK_EQ(audio.SecondsOf(played[1]), doctest::Approx(7.0 / 60)); // As far as if it had been heard.
	audio.Stop(important);
	// Two that are nearly as loud do not take turns.
	audio.SetVolume(played[0], 0.21f);
	audio.SetVolume(played[2], 0);
	stage.Steps(1);
	const SoundHandle third = audio.Play({.Sound = sound, .Volume = 0.2f});
	const SoundHandle fourth = audio.Play({.Sound = sound, .Volume = 0.22f});
	stage.Steps(1);
	CHECK_EQ(heard(), "xx -x");
	CHECK(audio.IsPlaying(third));
	CHECK(audio.IsPlaying(fourth));
}

TEST_CASE("A scene with music and sounds in space, from its file to what is heard")
{
	Stage stage;
	stage.Write("Hum.wav", Tests::MakeWav(Tests::Tone(500, 4800)));
	stage.Write("Car.wav", Tests::MakeWav(Tests::Tone(700, 4800)));
	stage.Assets.Refresh();
	stage.Scene.Add(stage.Put("Camera", {0, 0, 0}), Camera{});
	stage.PutSound("Music", {0, 0, 0}, {.Loops = true, .Volume = 0.4f, .Group = "Music", .IsInSpace = false});
	stage.PutSound("Hum", {-4, 0, 0}, {.Loops = true, .Far = 20, .Falloff = SoundFalloff::Linear});
	const Entity car = stage.PutSound("Car", {-20, 0, -3}, {.Loops = true});
	stage.Scene.Add(car, Body{.Kind = BodyKind::Kinematic, .Velocity = {10, 0, 0}});
	stage.Settings.Audio.Groups[0].Volume = 0.5f;

	REQUIRE(SaveSceneFile(stage.Folder / "Main.scene", stage.Scene));
	Result<LoadedScene> loaded = LoadSceneFile(stage.Folder / "Main.scene", stage.Components);
	REQUIRE(loaded.IsOk());
	CHECK(loaded->Problems.empty());
	Simulation game(std::move(loaded->Content), stage.Assets, stage.Settings, MakeEngineSystems());
	std::vector<float> heard;
	game.Audio().RecordInto(&heard);
	for (int step = 0; step < 60 * 17; ++step) // The music lasts 15 s and begins again.
		game.Step();

	// How strong one tone is on one side, for a tenth of a second. Of these three none disturbs another.
	const auto strengthOf = [&](double cycles, size_t side, double second)
	{
		std::complex<double> sum = 0;
		const size_t first = static_cast<size_t>(second * AudioMixer::Rate) + AudioMixer::Latency;
		for (size_t at = 0; at < 4800; ++at)
			sum += static_cast<double>(heard[2 * (first + at) + side]) *
				   std::polar(1.0, -2 * std::numbers::pi * cycles * static_cast<double>(at) / AudioMixer::Rate);
		return static_cast<float>(std::abs(sum) / 2400);
	};
	for (const double second : {0.5, 5.0, 14.95, 16.5})
	{
		CAPTURE(second);
		for (const size_t side : {0, 1})
			CHECK_EQ(strengthOf(200, side, second), doctest::Approx(0.5 * 0.4 * 0.5).epsilon(0.01));
		// 4 m to the left: as good as nothing on the right.
		CHECK_EQ(strengthOf(500, 0, second), doctest::Approx(0.5 * (1 - 3.0 / 19)).epsilon(0.01));
		CHECK_LT(strengthOf(500, 1, second), 0.02f);
	}
	// It comes from the left, passes in front after two seconds and goes to the right until it is too far away.
	CHECK_GT(strengthOf(700, 0, 1), 4 * strengthOf(700, 1, 1));
	CHECK_GT(strengthOf(700, 1, 2.95), 4 * strengthOf(700, 0, 2.95));
	const float passing = 0.5f * Middle * FalloffAt(3, 1, 30, SoundFalloff::Natural);
	CHECK_EQ(strengthOf(700, 0, 1.95), doctest::Approx(passing).epsilon(0.03));
	CHECK_EQ(strengthOf(700, 1, 1.95), doctest::Approx(passing).epsilon(0.03));
	CHECK_GT(strengthOf(700, 0, 1.95), strengthOf(700, 0, 1) * 2);
	CHECK_LT(strengthOf(700, 1, 5.1), 0.0001f);
}

TEST_CASE("The same game sounds the same, whatever its steps are cut into")
{
	const auto play = [](int stepsPerSecond, int seconds)
	{
		Stage stage;
		stage.Settings.StepsPerSecond = stepsPerSecond;
		stage.Scene.Add(stage.Put("Camera", {0, 0, 0}), Camera{});
		stage.PutSound("Music", {0, 0, 0}, {.Loops = true, .Volume = 0.5f, .Group = "Music", .IsInSpace = false});
		stage.PutSound("Loop", {3, 0, -2}, {.Loops = true, .Pitch = 1.3f, .Start = 0.03f});
		stage.PutSound("Loop", {-3, 0, -2}, {.Loops = true, .Pitch = 0.7f});
		stage.Play();
		return stage.Steps(stepsPerSecond * seconds);
	};
	const std::vector<float> first = play(60, 2);
	CHECK_EQ(first.size(), 2 * 2 * 48000);
	CHECK_GT(Tests::Loudness(first), 0.1f);
	CHECK(play(60, 2) == first);
	// Nothing in it moves, so other steps change nothing either.
	CHECK(play(50, 2) == first);
	CHECK(play(144, 2) == first);
	CHECK(play(7, 2) == first);
}

TEST_CASE("A streamed sound repeats without a gap for as long as it is played")
{
	Stage stage;
	const Entity music = stage.PutSound("Music", {0, 0, 0}, {.Loops = true, .IsInSpace = false});
	stage.Play();
	const std::vector<float> heard = Tests::Side(stage.Steps(60 * 32), 0);       // Twice through.
	CHECK_EQ(Tests::Crossings(heard), doctest::Approx(200 * 32).epsilon(0.002)); // Both channels hold one tone.
	CHECK_LT(Tests::LargestStep(heard), 0.02f);
	CHECK_EQ(stage.Source(music).Seconds, doctest::Approx(2.0).epsilon(0.001));
}

TEST_CASE("A sound whose file is replaced is played on, and is the new one the next time")
{
	Stage stage;
	const Entity source = stage.PutSound("Brief", {0, 0, 0}, {.IsInSpace = false});
	stage.Play();
	stage.Steps(2);
	stage.Write("Brief.wav", Tests::MakeWav(Tests::Steady(9600, 0.25f)));
	stage.Assets.Refresh();
	CHECK_SIDES(stage.Loudness(), 0.5f, 0.5f);
	stage.Source(source).Play();
	stage.Steps(1);
	CHECK_SIDES(stage.Loudness(), 0.25f, 0.25f);
	CHECK_EQ(stage.Audio().Playing()[0].Length, doctest::Approx(0.2f));
}

TEST_CASE("Tests cannot open the speakers")
{
	const auto opened = AudioDevice::Open(AudioDeviceKind::Speakers, [](std::span<float>) {});
	REQUIRE_FALSE(opened.IsOk());
	CHECK_EQ(opened.GetError().Message, "The environment variable ENGINE_NO_SOUND is set, so nothing is played");
	Speakers speakers;
	const auto mixer = std::make_shared<AudioMixer>();
	std::vector<MixerChange> changes;
	changes.push_back({.Number = 1, .What = Tests::MakeSound(Tests::Steady(48000), 2)});
	mixer->Submit(std::move(changes));
	speakers.Play(mixer);
	for (int at = 0; at < 200 && speakers.GetState().Problem.empty(); ++at)
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	CHECK_FALSE(speakers.GetState().IsOpen);
	CHECK_EQ(speakers.GetState().Problem, opened.GetError().Message);
	mixer->Advance(48000); // So whoever steps goes on mixing.
	CHECK_FALSE(mixer->IsSounding());
}

TEST_CASE("Speakers play what there is, and are only open while there is something")
{
	Log::SetEcho(false);
	Speakers speakers(AudioDeviceKind::Pretended);
	const auto wait = [&](auto&& until)
	{
		for (int at = 0; at < 500 && !until(); ++at)
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		return until();
	};
	Stage stage;
	stage.PutSound("Music", {0, 0, 0}, {.Loops = true, .IsInSpace = false});
	stage.Play();
	stage.Audio().RecordInto(nullptr);
	const std::shared_ptr<AudioMixer> mixer = stage.Audio().Mixer();
	speakers.Play(mixer);
	CHECK_FALSE(speakers.GetState().IsOpen); // There is no sound yet.
	stage.Game->Step();
	speakers.Update();
	CHECK(wait([&] { return speakers.GetState().IsOpen; }));
	const uint64_t before = mixer->Levels().empty() ? 0 : mixer->Levels().back().Number;
	// It is moved on without the game doing anything, and the file is read as far as is needed.
	CHECK(wait([&] { return !mixer->Levels().empty() && mixer->Levels().back().Number > before + 4; }));
	CHECK_EQ(mixer->Levels().back().All.Peak.x, doctest::Approx(0.5f).epsilon(0.01));
	speakers.Stop(mixer);
	CHECK(wait([&] { return !mixer->HasTail(); }));
	const uint64_t after = mixer->Levels().back().Number;
	stage.Steps(60); // The game does it itself again.
	CHECK_EQ(mixer->Levels().back().Number, after + 20);
}

// Measured by hand: TestStarter UnitTests --test-case="What sound costs" --no-skip
TEST_CASE("What sound costs" * doctest::skip())
{
	using Clock = std::chrono::steady_clock;
	const auto measure = [](const char* what, Stage& stage)
	{
		stage.Play();
		stage.Audio().RecordInto(nullptr);
		stage.Game->Step(); // It reads the files.
		std::vector<double> times;
		for (int i = 0; i < 600; i++)
		{
			const Clock::time_point start = Clock::now();
			stage.Game->Step();
			times.push_back(std::chrono::duration<double, std::milli>(Clock::now() - start).count());
		}
		std::ranges::sort(times);
		MESSAGE(std::string(what), ": ", times[times.size() / 2], " ms, at most ", times.back(), " ms");
	};
	{
		Stage stage;
		measure("A step without a sound", stage);
	}
	for (const float pitch : {1.0f, 1.1f, 3.0f})
	{
		CAPTURE(pitch);
		Stage stage;
		for (int i = 0; i < 64; i++)
			stage.PutSound("Loop", {i % 8, 0, i / 8}, {.Loops = true, .Volume = 0.01f, .Pitch = pitch});
		measure(pitch == 1  ? "64 sounds as they are"
				: pitch < 2 ? "64 sounds a little faster"
							: "64 sounds three times as fast",
			stage);
	}
	{
		Stage stage;
		for (int i = 0; i < 1000; i++)
			stage.PutSound("Loop", {i % 40, 0, i / 40}, {.Loops = true, .Volume = 0.01f, .Pitch = 1.1f});
		measure("1000 sounds, of which 64 are heard", stage);
	}
	{
		Stage stage;
		for (int i = 0; i < 8; i++)
			stage.PutSound("Music", {0, 0, 0}, {.Loops = true, .Volume = 0.1f, .IsInSpace = false});
		measure("8 streamed sounds, read in the step itself", stage);
	}
}

TEST_SUITE_END();
