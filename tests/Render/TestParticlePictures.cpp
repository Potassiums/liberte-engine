#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/Image.h"
#include "Engine/Particles/EmitterStarters.h"
#include "Engine/Particles/ParticleModules.h"
#include "Render/ReferenceImage.h"
#include "Render/Stage.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <format>
#include <numeric>

using namespace Engine;
using Tests::Stage;
using K = ParticleModuleKind;
using N = ParticleNumber;
using V = ParticleVector;
using C = ParticleColor;

TEST_SUITE_BEGIN("Particles");

namespace
{

struct ParticleStage : Stage
{
	ParticleStage()
	{
		SetSky({.Color = vec3(0.02f), .Intensity = 1});
		Scene->Add<PostEffects>(
			Put("Effects", {0, 0, 0}), {.Tone = Tonemapper::None, .Bloom = 0, .Occlusion = 0, .AntiAliasing = false});
	}
	AssetId AddEffect(const std::string& name, const ParticleEffect& effect)
	{
		const std::string file = name + ".particles";
		const auto importer = MakeParticleEffectImporter();
		const Result<void> saved = importer.WriteContent(Assets.Folder() / file, &effect);
		REQUIRE_MESSAGE(saved.IsOk(), saved.GetError().Describe());
		REQUIRE(Assets.Refresh().empty());
		return Id(file);
	}
	Entity PutEffect(const char* name, const ParticleEffect& effect, vec3 at, ParticleSource source = {.Seed = 7})
	{
		const Entity entity = Put(name, at);
		source.Effect = AddEffect(name, effect);
		Scene->Add<ParticleSource>(entity, source);
		return entity;
	}
	void Step(int times = 1)
	{
		for (int i = 0; i < times; i++)
			StepParticles(*Scene, Assets, 1.0 / 60);
	}
	Image Draw(uvec2 size = {96, 72})
	{
		Image image = Picture(size);
		CHECK_EQ(Errors(), 0);
		return image;
	}
	// Forgets all particles that are on the card.
	void BeginDrawingAnew()
	{
		Renderer.reset();
		Renderer = SceneRenderer::Create(*Card, Assets).Take();
	}
};

// Particles that stay where they begin, each a square of light.
ParticleEmitter Still(float life, float size, vec4 color)
{
	ParticleEmitter emitter;
	emitter.Rate = N::Always(0);
	emitter.Start = {MakeParticleModule(K::Life, LifeModule{N::Always(life)}),
		MakeParticleModule(K::Size, SizeModule{N::Always(size)}),
		MakeParticleModule(K::Color, ColorModule{C::Always(color)})};
	return emitter;
}

double Brightness(const Image& image)
{
	uint64_t sum = 0;
	for (uint32_t y = 0; y < image.Height; y++)
		for (uint32_t x = 0; x < image.Width; x++)
			sum += image.At(x, y)[0] + image.At(x, y)[1] + image.At(x, y)[2];
	return static_cast<double>(sum) / (image.Width * image.Height * 3.0);
}

int LargestDifference(const Image& a, const Image& b)
{
	int most = 0;
	for (uint32_t y = 0; y < a.Height; y++)
		for (uint32_t x = 0; x < a.Width; x++)
			for (int i = 0; i < 3; i++)
				most = std::max(most, std::abs(int(a.At(x, y)[i]) - int(b.At(x, y)[i])));
	return most;
}

} // namespace

TEST_CASE("each emitter to begin with looks like its name")
{
	ParticleStage stage;
	stage.SetSky({.Color = vec3(0.05f, 0.06f, 0.09f)});
	stage.Scene->Each<PostEffects>([](Entity, PostEffects& effects) { effects = {}; });
	stage.Put("Floor", "Plane", {.Color = {0.25f, 0.25f, 0.27f, 1}, .Roughness = 0.9f}, {0, 0, 0}, vec3(0), vec3(60));
	const Entity sun = stage.Put("Sun", {0, 5, 0}, {-50, 30, 0});
	stage.Scene->Add<DirectionalLight>(sun, {.Intensity = 0.6f});
	struct Shown
	{
		EmitterStart Start;
		float At;
		vec3 Place;
	};
	const Shown all[] = {{EmitterStart::Fountain, 2, {-5.2f, 0, -2}}, {EmitterStart::Fire, 2, {-2.4f, 0.1f, 0}},
		{EmitterStart::Smoke, 4, {0, 0.1f, -2}}, {EmitterStart::Sparks, 1.5f, {2.4f, 0.6f, 0}},
		{EmitterStart::Explosion, 0.15f, {5.6f, 1.6f, -4}}, {EmitterStart::Dust, 5, {-3.2f, 1.2f, 3}},
		{EmitterStart::Shards, 0.6f, {1.8f, 0.3f, 3}}};
	for (const Shown& shown : all)
	{
		const ParticleEmitter emitter = MakeEmitter(shown.Start);
		stage.PutEffect(emitter.Name.c_str(), {.Emitters = {emitter}, .ShownAt = shown.At}, shown.Place);
	}
	stage.Look({0, 3.2f, 10.5f}, {0, 1.2f, -1.5f}, 42);
	const std::string wrong = CheckAgainstReference("Particles", stage.Picture({1280, 640}), stage.WithTextures());
	CHECK_EQ(stage.Errors(), 0);
	CHECK_MESSAGE(wrong.empty(), wrong);
}

TEST_CASE("who begins to look later sees the same particles")
{
	ParticleStage stage;
	stage.SetSky({.Color = vec3(0)});
	stage.Put("Floor", "Plane", {.Color = {0.3f, 0.3f, 0.3f, 1}}, {0, 0, 0}, vec3(0), vec3(20));
	// All that chance and time decide, but no Collision with the scene: that depends on what was seen on the way.
	ParticleEmitter emitter = MakeEmitter(EmitterStart::Fire);
	emitter.Update.push_back(MakeParticleModule(K::Vortex));
	emitter.Update.push_back(MakeParticleModule(K::Collide, CollideModule{.With = ParticleObstacle::Ground}));
	emitter.Bursts = {{.At = 0.3f, .Count = 30, .Times = 2}};
	emitter.Look.Blend = ParticleBlend::Mixed;
	ParticleEmitter shards = MakeEmitter(EmitterStart::Shards);
	shards.Update.back() = MakeParticleModule(K::Collide, CollideModule{.With = ParticleObstacle::Ground});
	stage.PutEffect("Fire", {.Emitters = {emitter, shards}}, {0, 0.1f, 0});
	stage.Look({0, 1.5f, 5}, {0, 1, 0});
	Image watched;
	for (int i = 0; i < 100; i++)
	{
		stage.Step(i % 3); // Pictures do not come as evenly as steps.
		watched = stage.Draw({160, 120});
	}
	const uint32_t count = stage.Renderer->Statistics().Particles;
	CHECK_GT(count, 60);
	stage.BeginDrawingAnew();
	const Image late = stage.Draw({160, 120});
	CHECK_EQ(stage.Renderer->Statistics().Particles, count);
	CHECK_LE(LargestDifference(watched, late), 1);
	stage.Step(30);
	CHECK_GT(LargestDifference(watched, stage.Draw({160, 120})), 20);
}

TEST_CASE("another seed gives other particles, and the same one the same")
{
	ParticleStage stage;
	stage.SetSky({.Color = vec3(0)});
	const Entity entity = stage.PutEffect("Fountain", {.Emitters = {MakeEmitter(EmitterStart::Fountain)}}, {0, 0, 0});
	stage.Look({0, 1, 5}, {0, 1, 0});
	const Image first = stage.Draw();
	stage.Scene->TryGet<ParticleSource>(entity)->Seed = 8;
	CHECK_GT(LargestDifference(first, stage.Draw()), 20);
	stage.Scene->TryGet<ParticleSource>(entity)->Seed = 7;
	CHECK_EQ(LargestDifference(first, stage.Draw()), 0);
}

TEST_CASE("particles are drawn from far to near, however many they are")
{
	// All fly along one line: those that were made last are red and the farthest from one side, and the first ones are
	// blue and the farthest from the other.
	ParticleStage stage;
	stage.SetSky({.Color = vec3(0)});
	ParticleEmitter line = Still(4, 0.5f, {1, 1, 1, 1});
	line.Rate = N::Always(800);
	line.Start.push_back(MakeParticleModule(K::Velocity, VelocityModule{V::Always({0, 0, 1})}));
	line.Update = {MakeParticleModule(K::Color, ColorModule{C::Along({{0, {1, 0, 0, 1}}, {1, {0, 0, 1, 1}}})})};
	stage.PutEffect("Line", {.Emitters = {line}, .ShownAt = 4}, {0, 0, 0});
	// Others, so that there is more than one to sort.
	for (int i = 0; i < 20; i++)
	{
		ParticleEmitter smoke = MakeEmitter(EmitterStart::Smoke);
		stage.PutEffect(std::format("Smoke {}", i).c_str(), {.Emitters = {smoke}}, {20, static_cast<float>(i), 0});
	}
	const auto middle = [&](float z)
	{
		stage.Look({0, 0, z}, {0, 0, 2});
		const Image image = stage.Draw({64, 64});
		return std::array<int, 3>{image.At(32, 32)[0], image.At(32, 32)[1], image.At(32, 32)[2]};
	};
	const auto front = middle(10), back = middle(-6);
	CHECK_GT(front[2], 200);
	CHECK_LT(front[0], 100);
	CHECK_GT(back[0], 200);
	CHECK_LT(back[2], 100);
	CHECK_GT(stage.Renderer->Statistics().Particles, 3200);
}

TEST_CASE("particles stop at what the camera sees")
{
	ParticleStage stage;
	stage.SetSky({.Color = vec3(0)});
	stage.Put("Floor", "Plane", {.IsUnlit = true, .Color = {0, 0, 0, 1}}, {0, 0, 0}, vec3(0), vec3(20));
	ParticleEmitter rain = Still(10, 0.2f, {1, 1, 1, 1});
	rain.Loops = false;
	rain.Bursts = {{.Count = 50}};
	rain.Start.push_back(MakeParticleModule(K::Shape, ShapeModule{.Shape = ParticleShape::Box, .Size = {2, 0.1f, 2}}));
	rain.Update = {
		MakeParticleModule(K::Force), MakeParticleModule(K::Collide, CollideModule{.Then = ParticleImpact::Stay})};
	stage.Look({0, 3, 4}, {0, 0, 0});
	const Entity entity = stage.PutEffect("Rain", {.Emitters = {rain}, .ShownAt = 3}, {0, 1.5f, 0});
	const double resting = Brightness(stage.Draw());
	CHECK_GT(resting, 1);

	const auto withImpact = [&](ParticleImpact then, bool isOn = true)
	{
		rain.Update[1] = MakeParticleModule(K::Collide, CollideModule{.Then = then});
		rain.Update[1].IsOn = isOn;
		stage.Scene->TryGet<ParticleSource>(entity)->Effect = stage.AddEffect(
			std::format("Rain {} {}", static_cast<int>(then), isOn), {.Emitters = {rain}, .ShownAt = 3});
		return Brightness(stage.Draw());
	};
	CHECK_GT(withImpact(ParticleImpact::Bounce), 1);
	CHECK_LT(withImpact(ParticleImpact::End), 0.01);
	CHECK_LT(withImpact(ParticleImpact::Stay, false), 0.01); // Below the floor.
}

TEST_CASE("a soft particle fades where something solid is close behind it")
{
	ParticleStage stage;
	stage.SetSky({.Color = vec3(0)});
	stage.Put("Wall", "Cube", {.IsUnlit = true, .Color = {0, 0, 0, 1}}, {0, 0, -0.5f}, vec3(0), {4, 4, 1});
	ParticleEmitter one = Still(10, 1, {1, 1, 1, 1});
	one.Loops = false;
	one.Bursts = {{.Count = 1}};
	one.Look.SoftDistance = 0.4f;
	const Entity entity = stage.PutEffect("Soft", {.Emitters = {one}}, {0, 0, 0.2f});
	stage.Look({0, 0, 3}, {0, 0, 0});
	const int soft = stage.Draw({64, 64}).At(32, 32)[0];
	one.Look.SoftDistance = 0;
	stage.Scene->TryGet<ParticleSource>(entity)->Effect = stage.AddEffect("Hard", {.Emitters = {one}});
	const int hard = stage.Draw({64, 64}).At(32, 32)[0];
	CHECK_GT(hard, 245);
	CHECK_GT(soft, 170); // A half of the light.
	CHECK_LT(soft, 205);
}

TEST_CASE("particles stay where they are when an emitter needs more room for others")
{
	ParticleStage stage;
	stage.SetSky({.Color = vec3(0)});
	ParticleEmitter emitter = Still(3, 0.15f, {1, 1, 1, 1});
	emitter.Rate = {.Kind = ParticleValueKind::Parameter, .Parameter = "Rate"};
	emitter.Start.push_back(MakeParticleModule(K::Shape, ShapeModule{.Radius = 1}));
	emitter.Look.Blend = ParticleBlend::Added;
	const ParticleEffect effect{.Emitters = {emitter}, .Parameters = {{.Name = "Rate", .Number = 10}}};
	const Entity entity = stage.PutEffect("Growing", effect, {0, 0, 0});
	// Another one that lies right behind it, and must not be written over.
	stage.PutEffect("Other", {.Emitters = {MakeEmitter(EmitterStart::Dust)}}, {0, 0, -3});
	stage.Look({0, 0, 4}, {0, 0, 0});
	Image few;
	for (int i = 0; i < 60; i++)
	{
		stage.Step();
		few = stage.Draw();
	}
	stage.Scene->TryGet<ParticleSource>(entity)->Set("rate", 4000.0f);
	Image many;
	for (int i = 0; i < 20; i++)
	{
		stage.Step();
		many = stage.Draw();
	}
	CHECK_GT(stage.Renderer->Statistics().Particles, 1300);
	int lost = 0;
	for (uint32_t y = 0; y < few.Height; y++)
		for (uint32_t x = 0; x < few.Width; x++)
			lost += few.At(x, y)[0] > 200 && many.At(x, y)[0] < 190;
	CHECK_EQ(lost, 0);
}

TEST_CASE("the oldest particles make room when there can be no more")
{
	ParticleStage stage;
	ParticleEmitter emitter = Still(5, 0.1f, {1, 1, 1, 1});
	emitter.Rate = N::Always(500);
	emitter.MostParticles = 100;
	stage.PutEffect("Few", {.Emitters = {emitter}, .ShownAt = 3}, {0, 0, 0});
	stage.Look({0, 0, 4}, {0, 0, 0});
	stage.Draw();
	CHECK_EQ(stage.Renderer->Statistics().Particles, 100);
}

TEST_CASE("particles stay behind a source that moves, or go along with it")
{
	ParticleStage stage;
	stage.SetSky({.Color = vec3(0)});
	ParticleEmitter emitter = Still(10, 0.2f, {1, 1, 1, 1});
	emitter.Rate = N::Always(0);
	emitter.RatePerMetre = 10;
	const auto drive = [&](const char* name, bool movesAlong)
	{
		emitter.MovesAlong = movesAlong;
		const Entity entity = stage.PutEffect(name, {.Emitters = {emitter}}, {-1, 0, 0});
		for (int i = 0; i < 40; i++)
		{
			stage.Scene->TryGet<Transform>(entity)->Position.x += 0.05f;
			stage.Step();
			stage.Draw();
		}
		CHECK_GE(stage.Renderer->Statistics().Particles, 19);
		const Image image = stage.Draw({96, 32});
		stage.Scene->Destroy(entity);
		int left = 0, right = 0;
		for (uint32_t x = 0; x < 96; x++)
			(x < 48 ? left : right) += image.At(x, 16)[0] > 60;
		return std::pair(left, right);
	};
	stage.Look({0, 0, 3}, {0, 0, 0});
	const auto trail = drive("Trail", false), along = drive("Along", true);
	CHECK_GT(trail.first, 8);
	CHECK_GT(trail.second, 8);
	CHECK_EQ(along.first, 0);
	CHECK_GT(along.second, 1); // One beside the other in the same place.
}

TEST_CASE("particles play the pictures of a sheet")
{
	ParticleStage stage;
	stage.SetSky({.Color = vec3(0)});
	Image sheet(32, 16);
	for (uint32_t y = 0; y < 16; y++)
		for (uint32_t x = 0; x < 32; x++)
			std::ranges::copy(x < 16 ? std::array<uint8_t, 4>{255, 0, 0, 255} : std::array<uint8_t, 4>{0, 255, 0, 255},
				sheet.At(x, y));
	REQUIRE(SavePng(stage.Folder / "Sheet.png", sheet).IsOk());
	REQUIRE(stage.Assets.Refresh().empty());
	AnyValue values = stage.Assets.ReadValues(stage.Id("Sheet.png")).Take();
	const Result<void> good =
		SetFields(values.GetType(), values.Data(), *ReadJson(R"({"Sheet.CellSize": [16, 16]})"), "Texture");
	REQUIRE_MESSAGE(good.IsOk(), good.GetError().Describe());
	REQUIRE(stage.Assets.WriteValues(stage.Id("Sheet.png"), values).IsOk());

	ParticleEmitter one = Still(1, 1, {1, 1, 1, 1});
	one.Loops = false;
	one.Bursts = {{.Count = 1}};
	one.Update = {MakeParticleModule(K::Frames)};
	one.Look.Texture = stage.Id("Sheet.png");
	stage.PutEffect("Sheet", {.Emitters = {one}}, {0, 0, 0});
	stage.Look({0, 0, 3}, {0, 0, 0});
	stage.Step(15);
	const Image early = stage.Draw({64, 64});
	stage.Step(30);
	const Image later = stage.Draw({64, 64});
	CHECK_GT(early.At(32, 32)[0], 200);
	CHECK_LT(early.At(32, 32)[1], 50);
	CHECK_LT(later.At(32, 32)[0], 50);
	CHECK_GT(later.At(32, 32)[1], 200);
}

TEST_CASE("bodies take their colour, and what is out of reach is not drawn")
{
	ParticleStage stage;
	stage.SetSky({.Color = vec3(0)});
	ParticleEmitter one = Still(10, 1, {0.1f, 2, 0.1f, 1});
	one.Loops = false;
	one.Bursts = {{.Count = 1}};
	one.Look = {.Kind = ParticleDrawKind::Mesh,
		.Mesh = BuiltInMesh("Cube"),
		.Material = stage.Add("White", {.IsUnlit = true, .Color = {0.4f, 0.4f, 0.4f, 1}})};
	ParticleEmitter dots = MakeEmitter(EmitterStart::Dust);
	stage.PutEffect("Body", {.Emitters = {one}}, {0, 0, 0});
	stage.PutEffect("Dots", {.Emitters = {dots}, .Reach = 5}, {0, 0, 100});
	stage.Look({0, 0, 4}, {0, 0, 0});
	const Image image = stage.Draw({64, 64});
	CHECK_EQ(stage.Renderer->Statistics().Particles, 1);
	CHECK_GT(image.At(32, 32)[1], 200);
	CHECK_LT(image.At(32, 32)[0], 80);
	CHECK_EQ(int(image.At(2, 2)[1]), 0);
	stage.Look({0, 0, 80}, {0, 0, 100});
	stage.Draw();
	CHECK_GT(stage.Renderer->Statistics().Particles, 20);
}

TEST_CASE("what a scene does not play is not shown, and what is over neither")
{
	ParticleStage stage;
	stage.Look({0, 1, 6}, {0, 1, 0});
	const Entity entity = stage.PutEffect(
		"Off", {.Emitters = {MakeEmitter(EmitterStart::Explosion)}, .ShownAt = 0.2f}, {0, 1, 0}, {.IsPlaying = false});
	const auto count = [&]
	{
		stage.Draw();
		return stage.Renderer->Statistics().Particles;
	};
	CHECK_EQ(count(), 0);
	ParticleSource& source = *stage.Scene->TryGet<ParticleSource>(entity);
	stage.Step(30);
	CHECK_EQ(count(), 0);
	source.Play();
	stage.Step(12);
	CHECK_EQ(count(), 160);
	stage.Step(150);
	CHECK_EQ(count(), 0);
	CHECK_FALSE(source.IsPlaying);
	source.IsPlaying = true; // As scripts begin it again.
	stage.Step(12);
	CHECK_EQ(count(), 160);
}
