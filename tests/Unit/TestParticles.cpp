#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Core/File.h"
#include "Engine/Game/EngineTypes.h"
#include "Engine/Particles/EmitterStarters.h"
#include "Engine/Particles/ParticleProgram.h"
#include "Engine/World/World.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

#include <cmath>
#include <limits>

using namespace Engine;
using K = ParticleModuleKind;
using N = ParticleNumber;

TEST_SUITE_BEGIN("Particles");

namespace
{

EmitterSchedule ScheduleOf(const ParticleEmitter& emitter, float chance = 0.5f)
{
	static const ParticleEffect effect;
	static const std::vector<ParticleParameterValue> none;
	return EmitterSchedule(emitter, ParticleParameters(effect, none), chance);
}

std::string ProblemOf(const char* json)
{
	const Result<ParticleEffect> effect = FromJson<ParticleEffect>(*ReadJson(json), "Effect");
	return effect ? "" : effect.GetError().Message;
}

struct ParticleWorld
{
	ParticleWorld()
	{
		REQUIRE(Assets.Open(Folder.Path()).empty());
		AddEngineComponents(Components);
		Content = std::make_unique<World>(Components);
	}
	ParticleSource& Put(const ParticleEffect& effect, const ParticleSource& source = {})
	{
		const std::string file = std::to_string(Content->Count()) + ".particles";
		REQUIRE(MakeParticleEffectImporter().WriteContent(Folder / file, &effect).IsOk());
		REQUIRE(Assets.Refresh().empty());
		At = Content->Create("Effect");
		ParticleSource& out = Content->Add<ParticleSource>(At, source);
		out.Effect = Assets.FindFile(file)->Id;
		return out;
	}
	void Step(int times)
	{
		for (int i = 0; i < times; i++)
			StepParticles(*Content, Assets, 1.0 / 60);
	}

	Tests::TemporaryFolder Folder;
	AssetDatabase Assets;
	ComponentRegistry Components;
	std::unique_ptr<World> Content;
	Entity At = Entity::None;
};

} // namespace

TEST_CASE("an emitter makes as many particles as its rate and its bursts say")
{
	ParticleEmitter emitter{.Delay = 1, .Duration = 2, .Rate = N::Always(10)};
	emitter.Bursts = {{.At = 0, .Count = 5}, {.At = 0.5f, .Count = 2, .Times = 3, .Every = 0.25f}};
	const EmitterSchedule loops = ScheduleOf(emitter);
	CHECK_EQ(loops.MadeUntil(1), 0);
	CHECK_EQ(loops.MadeUntil(1.01), 5);
	CHECK_EQ(loops.MadeUntil(1.55), 5 + 5 + 2);
	CHECK_EQ(loops.MadeUntil(1.8), 5 + 8 + 4);
	CHECK_EQ(loops.MadeUntil(3), 20 + 11);
	CHECK_EQ(loops.MadeUntil(3.05), 20 + 11 + 5);
	CHECK_EQ(loops.MadeUntil(1 + 2 * 1000), 31000);
	CHECK_EQ(loops.PhaseAt(2.5), doctest::Approx(0.75));

	emitter.Loops = false;
	CHECK_EQ(ScheduleOf(emitter).MadeUntil(100), 31);
	CHECK_EQ(ScheduleOf(emitter).PhaseAt(100), doctest::Approx(1));
	emitter.IsOn = false;
	CHECK_EQ(ScheduleOf(emitter).MadeUntil(100), 0);
	CHECK_FALSE(ScheduleOf(emitter).MakesAny());
}

TEST_CASE("a rate may follow a curve or be left to chance")
{
	ParticleEmitter emitter{.Duration = 4, .Rate = N::Along({{0, 0}, {0.5f, 20}, {1, 0}})};
	const EmitterSchedule curve = ScheduleOf(emitter);
	CHECK_EQ(curve.MadeUntil(2), 20);
	CHECK_EQ(curve.MadeUntil(1), 5);
	CHECK_EQ(curve.MadeUntil(4), 40);
	CHECK_EQ(curve.MadeUntil(6), 60);
	emitter.Rate = N::Between(10, 30);
	CHECK_EQ(ScheduleOf(emitter, 0).MadeUntil(1), 10);
	CHECK_EQ(ScheduleOf(emitter, 0.5f).MadeUntil(1), 20);
}

TEST_CASE("ticks add up to all particles, none is missed and none comes twice")
{
	for (const float rate : {60.0f, 59.0f, 7.3f, 1000.0f, 100000.0f})
	{
		const EmitterSchedule schedule = ScheduleOf({.Duration = 0.7f, .Rate = N::Always(rate)});
		uint64_t last = 0;
		for (int tick = 1; tick <= 6000; tick++)
		{
			const uint64_t now = schedule.MadeUntil(tick * s_ParticleTick);
			REQUIRE_GE(now, last);
			REQUIRE_LE(static_cast<double>(now - last), std::ceil(static_cast<double>(rate) / 60) + 1);
			last = now;
		}
		CHECK_EQ(static_cast<double>(last), doctest::Approx(static_cast<double>(rate) * 100).epsilon(0.002));
	}
}

TEST_CASE("there is room for all that can be alive at the same time")
{
	const std::vector<ParticleEmitter> emitters = {{.Duration = 2, .Rate = N::Always(33)},
		{.Duration = 0.5f, .Rate = N::Always(0), .Bursts = {{.Count = 9, .Times = 3}}},
		{.Duration = 3, .Loops = false, .Rate = N::Along({{0, 100}, {1, 0}}), .Bursts = {{.At = 1, .Count = 50}}}};
	for (const ParticleEmitter& emitter : emitters)
		for (const double life : {0.1, 0.9, 2.0, 7.0})
		{
			const EmitterSchedule schedule = ScheduleOf(emitter);
			const uint64_t room = schedule.MostWithin(life);
			uint64_t most = 0;
			for (int tick = 0; tick < 1200; tick++)
				most = std::max(
					most, schedule.MadeUntil(tick * s_ParticleTick + life) - schedule.MadeUntil(tick * s_ParticleTick));
			CHECK_GE(room, most);
			CHECK_LE(room, most * 3 + 10); // Not much more than that.
		}
}

TEST_CASE("an effect is checked when it is read, and says what is wrong")
{
	CHECK_EQ(ProblemOf(R"({"Emitters": [{"Name": "A"}]})"), "");
	CHECK_EQ(
		ProblemOf(R"({"Emitters": [{"Name": "A", "Start": [{"Kind": "Life", "Values": {"Seconds": {"Value": 2}}}]}]})"),
		"");
	CHECK_NE(ProblemOf(R"({"Emitters": [{"Name": "A"}, {"Name": "A"}]})").find("two Emitters are named \"A\""),
		std::string::npos);
	const std::string misplaced = ProblemOf(R"({"Emitters": [{"Name": "A", "Start": [{"Kind": "Force"}]}]})");
	CHECK_NE(misplaced.find("Emitters[0].Start[0] cannot be a Force: that belongs into Update"), std::string::npos);
	CHECK_NE(misplaced.find("Life"), std::string::npos);
	const std::string unknown =
		ProblemOf(R"({"Emitters": [{"Name": "A", "Start": [{"Kind": "Life", "Values": {"Second": 1}}]}]})");
	CHECK_NE(unknown.find("Did you mean 'Seconds'?"), std::string::npos);
	CHECK_NE(
		ProblemOf(R"({"Parameters": [{"Name": "Heat"}, {"Name": "heat"}]})").find("two Parameters"), std::string::npos);
	CHECK_NE(ProblemOf(R"({"Emitters": [{"Name": "A", "Rate": {"Kind": "Curve", "Keys": [[1, 2], [0, 1]]}}]})")
				 .find("in the order of their At"),
		std::string::npos);
}

TEST_CASE("a value can only be taken from a parameter that is there and of its kind")
{
	const auto problem = [](const char* emitter)
	{
		return ProblemOf(std::format(R"({{"Emitters": [{{"Name": "A", {}}}], "Parameters": [{{"Name": "Heat"}},
			{{"Name": "Height"}}, {{"Name": "Tint", "Kind": "Color"}}]}})",
			emitter)
				.c_str());
	};
	CHECK_EQ(problem(R"("Rate": {"Kind": "Parameter", "Parameter": "heat"})"), "");
	CHECK_EQ(problem(R"("Rate": {"Kind": "Parameter"})"), ""); // None has been chosen yet.
	CHECK_EQ(problem(R"("Rate": {"Kind": "Constant", "Parameter": "Gone"})"), "");
	CHECK_EQ(problem(R"("Rate": {"Kind": "Parameter", "Parameter": "Heatt"})"),
		"Effect: Emitters[0].Rate is taken from the parameter 'Heatt', which the effect does not have. Did you mean "
		"'Heat'? It can be taken from Heat or Height");
	CHECK_EQ(problem(R"("Rate": {"Kind": "Parameter", "Parameter": "Tint"})"),
		"Effect: Emitters[0].Rate is taken from the parameter 'Tint', which is a Color and not a Number. It can be "
		"taken from Heat or Height");
	// The same in a module, also in one that is switched off.
	CHECK_EQ(problem(R"("Update": [{"Kind": "Drag"}, {"Kind": "Force", "IsOn": false,
			"Values": {"Acceleration": {"Kind": "Parameter", "Parameter": "Heat"}}}])"),
		"Effect: Emitters[0].Update[1].Values.Acceleration is taken from the parameter 'Heat', which is a Number and "
		"not a Vector. None of its Parameters is a Vector");
}

TEST_CASE("what is taken from a parameter goes on being so when that gets another name")
{
	const auto from = [](const char* name) { return N{.Kind = ParticleValueKind::Parameter, .Parameter = name}; };
	ParticleEffect effect{.Emitters = {{.Name = "A", .Rate = from("Heat")}, {.Name = "B", .Rate = from("Speed")}},
		.Parameters = {{.Name = "Heat"}, {.Name = "Speed"}}};
	effect.Emitters[1].Start = {MakeParticleModule(K::Life, LifeModule{from("heat")}), MakeParticleModule(K::Turn)};
	effect.Emitters[1].Update = {MakeParticleModule(K::Drag, DragModule{.Drag = from("Speed")})};
	const ParticleEffect before = effect;
	effect.RenameParameter(0, "Warmth");
	CHECK(CheckParticleEffect(effect).IsOk());
	CHECK_EQ(effect.Parameters[0].Name, "Warmth");
	CHECK_EQ(effect.Emitters[0].Rate, from("Warmth"));
	CHECK_EQ(effect.Emitters[1].Start[0], MakeParticleModule(K::Life, LifeModule{from("Warmth")}));
	CHECK_EQ(effect.Emitters[1].Start[1], before.Emitters[1].Start[1]);
	CHECK_EQ(effect.Emitters[1].Rate, before.Emitters[1].Rate);
	CHECK_EQ(effect.Emitters[1].Update, before.Emitters[1].Update);
}

TEST_CASE("every module can be made, and only what is not as it comes is written")
{
	for (int i = 0; i < static_cast<int>(K::Count); i++)
	{
		const ParticleModuleInfo& info = InfoOf(static_cast<K>(i));
		CAPTURE(info.Name);
		CHECK((info.IsForStart || info.IsForUpdate));
		CHECK_EQ(MakeParticleModule(info.Kind).Values, Json::MakeObject());
	}
	const ParticleModule life = MakeParticleModule(K::Life, LifeModule{N::Between(1, 3)});
	CHECK_EQ(life.Values, *ReadJson(R"({"Seconds": {"Kind": "Random", "Value": 1, "Most": 3}})"));
	LifeModule read;
	REQUIRE(FromJson(TypeOf<LifeModule>(), &read, life.Values, "Values").IsOk());
	CHECK_EQ(read.Seconds, N::Between(1, 3));
	// A value that differs from what the module comes with only by being nothing is not lost.
	const ParticleModule level = MakeParticleModule(K::Turn, TurnModule{N::Always(0)});
	TurnModule turn;
	REQUIRE(FromJson(TypeOf<TurnModule>(), &turn, level.Values, "Values").IsOk());
	CHECK_EQ(turn.Degrees, N::Always(0));
}

TEST_CASE("each emitter to begin with is valid and stays the same in a file")
{
	for (int i = 0; i < static_cast<int>(EmitterStart::Count); i++)
	{
		const ParticleEffect effect{.Emitters = {MakeEmitter(static_cast<EmitterStart>(i))}};
		CAPTURE(effect.Emitters[0].Name);
		const Result<ParticleEffect> again = FromJson<ParticleEffect>(ToJson(effect), "Effect");
		REQUIRE_MESSAGE(again.IsOk(), again.GetError().Describe());
		CHECK_EQ(*again, effect);
	}
}

TEST_CASE("values are packed for the card with what a source says instead of the effect")
{
	ParticleEffect effect;
	effect.Parameters = {
		{.Name = "Heat", .Number = 3}, {.Name = "Tint", .Kind = ParticleParameterKind::Color, .Color = {1, 0, 0, 1}}};
	ParticleEmitter emitter;
	emitter.Start = {
		MakeParticleModule(K::Life, LifeModule{{.Kind = ParticleValueKind::Parameter, .Parameter = "heat"}}),
		MakeParticleModule(K::Shape),
		MakeParticleModule(K::Color, ColorModule{{.Kind = ParticleValueKind::Parameter, .Parameter = "Tint"}})};
	emitter.Start[1].IsOn = false;
	emitter.Update = {MakeParticleModule(K::Size, SizeModule{N::Along({{0, 0}, {1, 63}})})};
	const std::vector<ParticleParameterValue> own = {{"HEAT", 5}};
	PackedParticles packed;
	const PackedParticleEmitter out = PackEmitter(emitter, ParticleParameters(effect, own), packed);
	CHECK_EQ(out.StartCount, 2);
	CHECK_EQ(out.UpdateCount, 1);
	CHECK_EQ(out.LongestLife, 5);
	REQUIRE_EQ(packed.Modules.size(), 3);
	CHECK_EQ(packed.Modules[0].Inputs[0].A.x, 5);
	CHECK_EQ(packed.Modules[0].Inputs[0].How.x, 0);
	CHECK_EQ(packed.Modules[1].Inputs[0].A, vec4(1, 0, 0, 1));
	REQUIRE_EQ(packed.Curves.size(), PackedParticles::s_CurveSteps);
	CHECK_EQ(packed.Curves[10].x, doctest::Approx(10));
	// One that is off leaves the chances of the others as they are.
	CHECK_EQ(packed.Modules[1].Head.y, 12);
}

TEST_CASE("a source plays, ends, and begins again")
{
	ParticleWorld world;
	ParticleEffect effect{.Emitters = {{.Name = "A", .Duration = 0.5f, .Loops = false}}};
	effect.Emitters[0].Start = {MakeParticleModule(K::Life, LifeModule{N::Always(1)})};
	ParticleSource& source = world.Put(effect);
	world.Step(1);
	CHECK_EQ(source.Seconds, doctest::Approx(1.0 / 60));
	CHECK_EQ(source.Round, 1);
	world.Step(80);
	CHECK(source.IsPlaying);
	world.Step(20);
	CHECK_FALSE(source.IsPlaying); // After a half second and a life.
	CHECK_EQ(source.EndedAt, doctest::Approx(0.5));

	source.IsPlaying = true;
	world.Step(1);
	CHECK_EQ(source.Round, 1);
	CHECK_EQ(source.BeganAt, doctest::Approx(101.0 / 60));
	source.IsPlaying = false;
	world.Step(1);
	CHECK_EQ(source.EndedAt, doctest::Approx(102.0 / 60));

	source.Play();
	world.Step(1);
	CHECK_EQ(source.Round, 2);
	CHECK_EQ(source.Seconds, doctest::Approx(1.0 / 60));
	CHECK(std::isinf(source.EndedAt));
}

TEST_CASE("a source goes when it is over, if it should")
{
	ParticleWorld world;
	ParticleEffect effect{.Emitters = {{.Name = "A", .Duration = 0.2f, .Loops = false}}};
	world.Put(effect, {.RemovesEntity = true});
	const Entity over = world.At;
	world.Put(effect, {.IsPlaying = false, .RemovesEntity = true});
	const Entity waiting = world.At;
	effect.Emitters[0].Loops = true;
	world.Put(effect, {.Speed = 10, .RemovesEntity = true});
	const Entity endless = world.At;
	world.Step(60);
	CHECK(world.Content->IsAlive(over)); // Its last particles live for a second.
	world.Step(20);
	CHECK_FALSE(world.Content->IsAlive(over));
	CHECK(world.Content->IsAlive(waiting)); // It has not been played yet.
	CHECK(world.Content->IsAlive(endless));
	// Once it is ended it goes, too.
	world.Content->TryGet<ParticleSource>(endless)->IsPlaying = false;
	world.Step(20);
	CHECK_FALSE(world.Content->IsAlive(endless));
}

TEST_CASE("speed and start change the time of a source")
{
	ParticleWorld world;
	ParticleSource& source = world.Put({.Emitters = {{.Name = "A"}}}, {.Speed = 2, .Start = 3});
	world.Step(30);
	CHECK_EQ(source.Seconds, doctest::Approx(4));
	source.Speed = 0;
	world.Step(30);
	CHECK_EQ(source.Seconds, doctest::Approx(4));
}

TEST_CASE("ranges are given out, taken back and joined")
{
	RangeAllocator room;
	CHECK_FALSE(room.Take(1));
	room.Grow(100);
	const uint32_t a = *room.Take(30), b = *room.Take(30), c = *room.Take(40);
	CHECK_EQ(room.Used(), 100);
	CHECK_FALSE(room.Take(1));
	room.Free(a, 30);
	room.Free(c, 40);
	CHECK_EQ(*room.Take(25), a); // The smallest that is large enough.
	room.Free(a, 25);
	room.Free(b, 30);
	CHECK_EQ(room.Used(), 0);
	CHECK_EQ(*room.Take(100), 0);
	room.Grow(150);
	CHECK_EQ(*room.Take(50), 100);
	CHECK_EQ(room.Used(), 150);
}
