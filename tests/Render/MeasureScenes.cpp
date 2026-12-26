// How long pictures take. Skipped by the tests, because a busy computer says nothing about it; docs/RENDERER.md says
// how to run it, and what came out.
#include "Editor/ShaderGraph/ShaderMaker.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Interface/InterfaceLayout.h"
#include "Engine/Particles/ParticleModules.h"
#include "Engine/Particles/ParticleSource.h"
#include "Engine/ShaderGraph/ShaderNodes.h"
#include "Render/Stage.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <format>
#include <iostream>
#include <random>

using namespace Engine;
using Tests::Stage;
using Color = std::array<uint8_t, 4>;

TEST_SUITE_BEGIN("Scenes");

static float Percentile(std::vector<float> values, float share)
{
	std::ranges::sort(values);
	return values[static_cast<size_t>(share * static_cast<float>(values.size() - 1))];
}

// Pictures as a game draws them: a new one each time, no more than two of them waiting for the card.
static void Measure(Stage& stage, const char* name, uvec2 size)
{
	using Clock = std::chrono::steady_clock;
	nvrhi::IDevice* device = stage.Card->Nvrhi();
	const nvrhi::TextureHandle picture = device->createTexture(nvrhi::TextureDesc()
			.setWidth(size.x)
			.setHeight(size.y)
			.setFormat(nvrhi::Format::RGBA8_UNORM)
			.setIsRenderTarget(true)
			.enableAutomaticStateTracking(nvrhi::ResourceStates::RenderTarget));
	const nvrhi::FramebufferHandle target =
		device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(picture));
	const std::shared_ptr<ViewBuffers> buffers = stage.Renderer->MakeBuffers();
	const nvrhi::CommandListHandle commands = device->createCommandList();
	std::array<nvrhi::EventQueryHandle, 2> done{device->createEventQuery(), device->createEventQuery()};

	std::vector<float> frames, processor, gathering;
	std::vector<std::pair<std::string, std::vector<float>>> passes;
	const RenderCamera start = stage.Eye;
	RenderScene scene;
	constexpr int Warmup = 60, Count = 600;
	Clock::time_point last = Clock::now();
	for (int i = 0; i < Warmup + Count; i++)
	{
		const float way = std::sin(static_cast<float>(i) * 0.02f);
		if (start.Lens.Kind == Projection::Orthographic) // A flat scene: along it.
			stage.Eye.Position = start.Position + vec3(way, 0, 0);
		else
			stage.Eye.Rotation = FromEulerDegrees({0, 15 * way, 0}) * start.Rotation;
		const Clock::time_point begin = Clock::now();
		MoveClocks(*stage.Scene, 1.0 / 60);
		StepParticles(*stage.Scene, stage.Assets, 1.0 / 60);
		GatherScene(*stage.Scene, stage.Renderer->Animations(), scene);
		const Clock::time_point gathered = Clock::now();
		commands->open();
		RenderView view{.Eye = stage.Eye, .Seconds = 1.0f / 60};
		InterfaceLayout over;
		if (stage.Scene->HasAny<Screen>())
		{
			over = LayOut(*stage.Scene, stage.Assets.Kept<TextBook>(), vec2(size));
			view.Interface = &over;
		}
		stage.Renderer->Render(commands, target, scene, view, *buffers);
		commands->close();
		device->executeCommandList(commands);
		const Clock::time_point drawn = Clock::now();
		const nvrhi::EventQueryHandle& event = done[static_cast<size_t>(i) % 2];
		device->resetEventQuery(event);
		device->setEventQuery(event, nvrhi::CommandQueue::Graphics);
		if (i > 0)
			device->waitEventQuery(done[static_cast<size_t>(i + 1) % 2]);
		device->runGarbageCollection();
		const Clock::time_point now = Clock::now();
		if (i >= Warmup)
		{
			frames.push_back(std::chrono::duration<float, std::milli>(now - last).count());
			processor.push_back(std::chrono::duration<float, std::milli>(drawn - begin).count());
			gathering.push_back(std::chrono::duration<float, std::milli>(gathered - begin).count());
			for (const PassTimer::Pass& pass : stage.Renderer->Statistics().Passes)
			{
				auto found = std::ranges::find(passes, pass.Name, &std::pair<std::string, std::vector<float>>::first);
				if (found == passes.end())
					found = passes.insert(passes.end(), {pass.Name, {}});
				found->second.push_back(pass.Milliseconds);
			}
		}
		last = now;
	}
	device->waitForIdle();
	stage.Eye = start;
	const RenderStatistics& statistics = stage.Renderer->Statistics();
	std::cout << std::format("{}, {} x {}: {} parts, {} draws, {:.1f} million triangles, {} lamps, {} lamp shadow maps",
					 name, size.x, size.y, statistics.Parts, statistics.DrawCalls,
					 static_cast<double>(statistics.Triangles) / 1e6, statistics.Lamps, statistics.LampShadowMaps)
			  << '\n';
	std::cout << std::format("  a picture: {:.2f} ms, 99 of 100 within {:.2f} ms, longest {:.2f} ms",
					 Percentile(frames, 0.5f), Percentile(frames, 0.99f), Percentile(frames, 1))
			  << '\n';
	std::cout << std::format("  processor: {:.2f} ms, 99 of 100 within {:.2f} ms, at best {:.2f} ms; {:.2f} ms of it, "
							 "at best {:.2f} ms, for "
							 "reading the world\n",
		Percentile(processor, 0.5f), Percentile(processor, 0.99f), Percentile(processor, 0.05f),
		Percentile(gathering, 0.5f), Percentile(gathering, 0.05f));
	float sum = 0;
	for (const auto& [pass, times] : passes)
	{
		sum += Percentile(times, 0.5f);
		std::cout << std::format("    {:<18}{:.3f} ms", pass, Percentile(times, 0.5f)) << '\n';
	}
	std::cout << std::format("    {:<18}{:.3f} ms on the card", "together", sum) << '\n';
}

TEST_CASE("How long pictures of 1920 x 1080 take" * doctest::skip())
{
	Stage stage({"Showcase", "Skies"}, false);
	MESSAGE(stage.Card->Adapter().Name);
	stage.PutModel("Showcase/Showcase.gltf");
	stage.SetSky({.Texture = stage.Id("Skies/kloofendal_48d_partly_cloudy_puresky.hdr"), .Intensity = 0.5f});
	Measure(stage, "Showcase", {1920, 1080});

	// Under a sky that is another one in every picture.
	const Entity atmosphere = stage.Scene->Create("Atmosphere");
	stage.Scene->Add<Atmosphere>(atmosphere, {.Time = 17, .Speed = 1});
	Measure(stage, "Showcase with a running clock", {1920, 1080});
	stage.Scene->TryGet<Atmosphere>(atmosphere)->Speed = 0;
	Measure(stage, "Showcase with a clock that stands", {1920, 1080});
	stage.Scene->Destroy(atmosphere);

	// A hundred of them, and two hundred lamps more.
	for (int i = 1; i < 100; i++)
	{
		const Entity copy = stage.PutModel("Showcase/Showcase.gltf");
		stage.Scene->TryGet<Transform>(copy)->Position = vec3((i % 10) * 12 - 54, 0, (i / 10) * 12 - 54);
	}
	std::vector<Entity> extra;
	stage.Scene->Each<DirectionalLight>([&](Entity entity, DirectionalLight&) { extra.push_back(entity); });
	for (size_t i = 1; i < extra.size(); i++)
		stage.Scene->Remove<DirectionalLight>(extra[i]);
	for (int i = 0; i < 200; i++)
		stage.Scene->Add<PointLight>(
			stage.Put("Lamp", vec3((i % 20) * 6 - 57, 1.5f, (i / 20) * 12 - 57)), {.Intensity = 3, .Range = 6});
	stage.Look(vec3(0, 6, 50), vec3(0, 0, 0), 60);
	Measure(stage, "A hundred showcases", {1920, 1080});

	// Many different things.
	for (int i = 0; i < 20000; i++)
		stage.Scene->Add<MeshRenderer>(
			stage.Put("Box", vec3((i % 200) - 100, 4 + i % 7, (i / 200) - 50), vec3(0, i, 0), vec3(0.4f)),
			{BuiltInMesh("Cube"), {}, true});
	Measure(stage, "With 20,000 boxes above", {1920, 1080});
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("How long nodes take" * doctest::skip())
{
	Stage stage({}, false);
	Editor::ShaderMaker maker(stage.Assets);
	stage.Renderer->TakeShadersFrom(maker);
	MESSAGE(stage.Card->Adapter().Name);
	stage.Look(vec3(0, 3, 0.01f), vec3(0)); // The floor fills the picture.
	const Entity floor = stage.Put("Floor", "Plane", {}, vec3(0), vec3(0), vec3(50));
	Measure(stage, "Without nodes", {1920, 1080});
	const auto measure = [&](const char* name, ShaderNodeKind kind, const char* output, Json values)
	{
		ShaderGraph graph;
		ShaderNode node = MakeShaderNode(kind);
		node.Id = 2;
		for (const Json::Member& value : values.AsObject())
			node.Values.Set(value.Name, value.Value);
		graph.Nodes.push_back(std::move(node));
		REQUIRE(graph.Connect({2, output, 1, "BaseColor"}).IsOk());
		AnyValue content(TypeOf<ShaderGraph>());
		*static_cast<ShaderGraph*>(content.Data()) = std::move(graph);
		Material material;
		material.Shader = *stage.Assets.Create(std::string(name) + ".shader", content);
		stage.Scene->TryGet<MeshRenderer>(floor)->Materials = {stage.Add(name, material)};
		maker.Poll();
		maker.Finish();
		Measure(stage, name, {1920, 1080});
	};
	const Json detailed = Json::MakeObject({{"Scale", 12}, {"Detail", 5}});
	measure("Noise", ShaderNodeKind::NoiseTexture, "Factor", detailed);
	measure("Noise in colours", ShaderNodeKind::NoiseTexture, "Color", detailed);
	measure("Cells", ShaderNodeKind::VoronoiTexture, "Distance", Json::MakeObject({{"Scale", 12}}));
	stage.Renderer.reset(); // It asks the maker.
}

TEST_CASE("How long an interface takes" * doctest::skip())
{
	Stage stage;
	MESSAGE(stage.Card->Adapter().Name);
	stage.SetSky({.Color = vec3(0.1f)});
	Measure(stage, "Nothing", {1920, 1080});

	const Entity top = stage.Scene->Create("Screen");
	stage.Scene->Add(top, Screen());
	const auto add = [&](const Box& box, Entity parent)
	{
		const Entity entity = stage.Scene->Create("Box", parent);
		stage.Scene->Add(entity, box);
		return entity;
	};
	const auto addPanel = [&](const char* text, int number, Entity parent)
	{
		const Entity panel = add({.Size = {180, 48}}, parent);
		stage.Scene->Add(panel, Picture{.Color = vec4(0.05f, 0.07f, 0.1f, 0.9f),
									.Radius = 8,
									.Border = 1,
									.BorderColor = vec4(1),
									.Shadow = 8});
		stage.Scene->Add(add({.Position = {12, 12}, .Fits = BoxFit::Both}, panel),
			Label{.Text = std::format("{} {}", text, number)});
	};
	// What is usual while one plays, and then more than any game has at once.
	const Entity row = add({.Anchor = BoxAnchor::BottomEdge, .Size = {0, 60}, .Left = 40, .Right = 40}, top);
	stage.Scene->Add(row, Stack{.Direction = StackDirection::Row});
	for (int i = 0; i < 10; i++)
		addPanel("Slot", i, row);
	Measure(stage, "Ten panels with a text", {1920, 1080});
	const Entity grid = add({.Anchor = BoxAnchor::Everything}, top);
	stage.Scene->Add(grid, Stack{.Direction = StackDirection::Row, .Gap = 2, .PerLine = 10});
	for (int i = 0; i < 500; i++)
		addPanel("Something worth", i, grid);
	Measure(stage, "510 of them", {1920, 1080});
}

TEST_CASE("How long 100,000 sprites take" * doctest::skip())
{
	Stage stage;
	MESSAGE(stage.Card->Adapter().Name);
	stage.SetSky({.Color = vec3(0.1f)});
	stage.Scene->Add<PostEffects>(
		stage.Put("Effects", vec3(0)), {.Tone = Tonemapper::None, .Bloom = 0, .Occlusion = 0, .AntiAliasing = false});
	stage.Eye.Position = {0, 0, 10};
	stage.Eye.Lens.Kind = Projection::Orthographic;
	stage.Eye.Lens.Height = 33.75f; // 32 pixels of the screen for a metre: two for each of a picture's.
	Measure(stage, "Nothing", {1920, 1080});

	// Eight pictures of 256 discs each, 16 pixels wide.
	std::vector<AssetId> sheets;
	for (int s = 0; s < 8; s++)
	{
		Image sheet(256, 256);
		for (uint32_t y = 0; y < 256; y++)
			for (uint32_t x = 0; x < 256; x++)
			{
				const float away = glm::length(vec2(x % 16, y % 16) - vec2(7.5f));
				const Color color{uint8_t(x), uint8_t(y), uint8_t(s * 30), uint8_t(away < 7 ? 255 : 0)};
				std::ranges::copy(color, sheet.At(x, y));
			}
		const std::string name = std::format("Sheet{}.png", s);
		REQUIRE(SavePng(stage.Folder / name, sheet).IsOk());
		REQUIRE(stage.Assets.Refresh().empty());
		sheets.push_back(stage.Id(name));
		AnyValue values = stage.Assets.ReadValues(sheets.back()).Take();
		TextureSettings& settings = *static_cast<TextureSettings*>(values.Data());
		settings.Filter = TextureFilter::Pixelated;
		settings.Sheet = {.PixelsPerMetre = 16, .CellSize = {16, 16}};
		REQUIRE(stage.Assets.WriteValues(sheets.back(), values).IsOk());
	}
	const Entity ground = stage.Put("Ground", vec3(-500, -500, 0));
	TileMap map{.Texture = sheets[0], .Layer = -1};
	for (int y = 0; y < 1000; y++)
		for (int x = 0; x < 1000; x++)
			map.Put({x, y}, (x * 7 + y * 13) % 256);
	stage.Scene->Add<TileMap>(ground, map);
	Measure(stage, "A map of 1000 x 1000 tiles", {1920, 1080});
	stage.Eye.Lens.Height = 1000;
	Measure(stage, "All of it", {1920, 1080});
	stage.Eye.Lens.Height = 33.75f;
	stage.Scene->Remove<TileMap>(ground);

	// All of them in the picture, first with a pixel of the screen for each of theirs, then with four.
	std::vector<Entity> sprites;
	std::minstd_rand random(1);
	const auto share = [&] { return static_cast<float>(random() % 65536) / 65536 - 0.5f; };
	for (int i = 0; i < 100'000; i++)
	{
		sprites.push_back(stage.Put("Sprite", vec3(share() * 58, share() * 32, 0)));
		stage.Scene->Add<SpriteRenderer>(
			sprites.back(), {.Texture = sheets[random() % 8], .Frame = int(random() % 256)});
	}
	const auto changeAll = [&](auto&& change)
	{
		for (const Entity sprite : sprites)
			change(*stage.Scene->TryGet<Transform>(sprite), *stage.Scene->TryGet<SpriteRenderer>(sprite));
	};
	changeAll([](Transform& at, SpriteRenderer&) { at.Position *= 2; });
	stage.Eye.Lens.Height = 67.5f;
	Measure(stage, "100,000 sprites 16 pixels wide, 12 deep", {1920, 1080});
	CHECK_EQ(stage.Renderer->Statistics().Sprites, 100'000);
	changeAll([](Transform&, SpriteRenderer& sprite) { sprite.SortsByHeight = true; });
	Measure(stage, "The same sorted by height", {1920, 1080});
	changeAll([](Transform& at, SpriteRenderer&) { at.Position /= 2; });
	stage.Eye.Lens.Height = 33.75f;
	Measure(stage, "32 pixels wide, 49 deep", {1920, 1080});
	stage.Eye.Lens.Height = 3.375f;
	Measure(stage, "With one of 100 in the picture", {1920, 1080});
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("How long a hundred characters take" * doctest::skip())
{
	using Clock = std::chrono::steady_clock;
	Stage stage({"Mannequin"}, false);
	MESSAGE(stage.Card->Adapter().Name);
	stage.Put("Floor", "Plane", {.Color = vec4(0.5f, 0.5f, 0.5f, 1), .Roughness = 0.9f}, vec3(0), vec3(0), vec3(60));
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-45, 40, 0)));
	stage.Look(vec3(0, 6, 17), vec3(0, 0, 0), 60);
	Measure(stage, "An empty floor", {1920, 1080});

	// Each goes between walking and running, and has something in its hand.
	const auto clip = [&](const char* name)
	{ return MotionClip{stage.Id("Mannequin/Mannequin.glb", "Animation", name)}; };
	for (int i = 0; i < 100; i++)
	{
		const Entity figure = stage.PutModel("Mannequin/Mannequin.glb");
		stage.Scene->TryGet<Transform>(figure)->Position = vec3((i % 10) * 1.6f - 7.2f, 0, (i / 10) * 1.6f - 7.2f);
		Animator& animator = *stage.Scene->TryGet<Animator>(figure);
		Motion move{
			.Name = "Move", .Clips = {clip("Walk"), clip("Run")}, .Blend = 0.1f + 0.008f * static_cast<float>(i)};
		move.Clips[1].At = 1;
		animator.Motions.push_back(move);
		animator.Playing = "Move";
		animator.Start = 0.07f * static_cast<float>(i);
		const Entity held = stage.Put("Held", vec3(0), vec3(0), vec3(0.05f, 0.05f, 0.4f), figure);
		stage.Scene->Add<JointAttachment>(held, {"RightHand"});
		stage.Scene->Add<MeshRenderer>(held, {BuiltInMesh("Cube"), {}, true});
	}
	AnimationPlayer player(stage.Assets);
	std::vector<float> steps;
	for (uint64_t i = 0; i < 1200; i++)
	{
		const Clock::time_point begin = Clock::now();
		player.Advance(*stage.Scene, 1.0f / 60, i);
		steps.push_back(std::chrono::duration<float, std::milli>(Clock::now() - begin).count());
	}
	std::cout << std::format(
		"A step of the game for a hundred characters: {:.2f} ms, 99 of 100 within {:.2f} ms, at best {:.2f} ms\n",
		Percentile(steps, 0.5f), Percentile(steps, 0.99f), Percentile(steps, 0.05f));
	Measure(stage, "A hundred characters", {1920, 1080});
	CHECK_EQ(stage.Renderer->Statistics().Skinned, 100);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("How long 100,000 particles take" * doctest::skip())
{
	Stage stage({}, false);
	MESSAGE(stage.Card->Adapter().Name);
	stage.Put("Floor", "Plane", {.Color = vec4(0.5f, 0.5f, 0.5f, 1), .Roughness = 0.9f}, vec3(0), vec3(0), vec3(60));
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-45, 40, 0)));
	stage.Look(vec3(0, 4, 14), vec3(0, 2, 0), 60);
	Measure(stage, "An empty floor", {1920, 1080});

	using Kind = ParticleModuleKind;
	ParticleEmitter emitter;
	emitter.Rate = ParticleNumber::Always(25000);
	emitter.Start = {MakeParticleModule(Kind::Life, LifeModule{ParticleNumber::Always(4)}),
		MakeParticleModule(Kind::Shape, ShapeModule{.Shape = ParticleShape::Box, .Size = {12, 1, 6}}),
		MakeParticleModule(Kind::Cone, ConeModule{.Speed = ParticleNumber::Between(3, 8)}),
		MakeParticleModule(Kind::Size, SizeModule{ParticleNumber::Between(0.02f, 0.05f)}),
		MakeParticleModule(Kind::Turn)};
	emitter.Update = {MakeParticleModule(Kind::Force), MakeParticleModule(Kind::Drag),
		MakeParticleModule(Kind::Color, ColorModule{ParticleColor::Along({{0, vec4(1)}, {1, vec4(1, 0.2f, 0, 0)}})})};
	const Entity source = stage.Put("Particles", vec3(0, 1, 0));
	const auto measure = [&](const char* name)
	{
		const std::string file = std::format("{}.particles", name);
		const ParticleEffect effect{.Emitters = {emitter}};
		REQUIRE(MakeParticleEffectImporter().WriteContent(stage.Assets.Folder() / file, &effect).IsOk());
		stage.Assets.Refresh();
		stage.Scene->Add<ParticleSource>(source, {.Effect = stage.Id(file), .Start = 4});
		Measure(stage, name, {1920, 1080});
		std::cout << "  " << stage.Renderer->Statistics().Particles << " particles\n";
		stage.Scene->Remove<ParticleSource>(source);
	};
	measure("Sorted");
	emitter.Look.Blend = ParticleBlend::Added;
	measure("Unsorted");
	emitter.Update.push_back(MakeParticleModule(Kind::Noise));
	emitter.Update.push_back(MakeParticleModule(Kind::Collide));
	emitter.Look.SoftDistance = 0.2f;
	measure("With turbulence, collision and soft edges");
	emitter.Look = {.Kind = ParticleDrawKind::Mesh, .Mesh = BuiltInMesh("Cube")};
	measure("Cubes with shadows");
}

TEST_SUITE_END();
