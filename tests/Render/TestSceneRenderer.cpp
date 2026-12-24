#include "Engine/Assets/BuiltIn.h"
#include "Engine/Assets/Material.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"
#include "Render/ReferenceImage.h"
#include "Render/Stage.h"

#include <doctest/doctest.h>

#include <algorithm>

using namespace Engine;
using Tests::CheckAgainstReference;
using Tests::Stage;

TEST_SUITE_BEGIN("Scenes");

namespace
{

// Only what a surface sends back, so that it can be compared with what was worked out by hand.
PostEffects Plain()
{
	PostEffects effects;
	effects.Tone = Tonemapper::None;
	effects.Bloom = 0;
	effects.Occlusion = 0;
	effects.AntiAliasing = false;
	return effects;
}

Sky Night()
{
	Sky sky;
	sky.Color = vec3(0);
	return sky;
}

float LightAt(const Image& image, uint32_t x, uint32_t y)
{
	const float value = static_cast<float>(image.At(x, y)[1]) / 255;
	return value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
}
float LightInMiddle(const Image& image)
{
	return LightAt(image, image.Width / 2, image.Height / 2);
}

// A white, matt floor seen from straight above.
void SetFloor(Stage& stage)
{
	stage.Put("Floor", "Plane", {.Color = vec4(1), .Roughness = 1}, vec3(0), vec3(0), vec3(50));
	stage.Eye.Position = vec3(0, 5, 0);
	stage.Eye.Rotation = FromEulerDegrees({-90, 0, 0});
	stage.Scene->Add<PostEffects>(stage.Scene->Create("Effects"), Plain());
	stage.SetSky(Night());
}

} // namespace

// --- pictures that were looked at ---

TEST_CASE("Shapes in the light of a sun and a sky")
{
	Stage stage;
	stage.Put("Floor", "Plane", {.Color = vec4(0.5f, 0.5f, 0.5f, 1), .Roughness = 0.9f}, vec3(0), vec3(0), vec3(20));
	stage.Put("Red", "Sphere", {.Color = vec4(0.8f, 0.1f, 0.05f, 1), .Roughness = 0.3f}, vec3(-1.3f, 0.5f, 0));
	stage.Put(
		"Gold", "Cone", {.Color = vec4(1, 0.72f, 0.3f, 1), .Metalness = 1, .Roughness = 0.3f}, vec3(-0.1f, 0.5f, 0));
	stage.Put("Box", "Cube", {.Color = vec4(0.1f, 0.3f, 0.7f, 1), .Roughness = 0.6f}, vec3(1.1f, 0.5f, -0.3f),
		vec3(0, 30, 0));
	stage.Put(
		"Pillar", "Cylinder", {.Color = vec4(0.2f, 0.6f, 0.3f, 1)}, vec3(2.3f, 1, -1.5f), vec3(0), vec3(0.6f, 2, 0.6f));
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-40, 60, 0)));
	stage.Look(vec3(0.5f, 2.2f, 5), vec3(0.2f, 0.5f, 0));
	CHECK_EQ(CheckAgainstReference("Shapes", stage.Picture()), "");
	CHECK_EQ(CheckAgainstReference("ShapesNormals", stage.Picture({640, 360}, RenderShow::Normals)), "");
	CHECK_EQ(CheckAgainstReference("ShapesOcclusion", stage.Picture({640, 360}, RenderShow::Occlusion)), "");

	stage.Eye.Lens.Kind = Projection::Orthographic;
	stage.Eye.Lens.Height = 4;
	CHECK_EQ(CheckAgainstReference("ShapesOrthographic", stage.Picture()), "");
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("A glTF scene with everything in it")
{
	Stage stage({"Showcase", "Skies"});
	stage.PutModel("Showcase/Showcase.gltf");
	stage.SetSky({.Texture = stage.Id("Skies/kloofendal_48d_partly_cloudy_puresky.hdr"), .Intensity = 0.5f});
	CHECK_EQ(CheckAgainstReference("Showcase", stage.Picture(), stage.WithTextures()), "");
	stage.Scene->Remove<DirectionalLight>(stage.Find("Sun"));
	stage.SetSky({.Texture = stage.Id("Skies/studio_small_09.hdr")});
	CHECK_EQ(CheckAgainstReference("ShowcaseStudio", stage.Picture(), stage.WithTextures()), "");
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Shadows of a sun, a spot light and a point light")
{
	Stage stage({"Showcase"});
	const Material grey{.Color = vec4(0.7f, 0.7f, 0.7f, 1), .Roughness = 0.9f};
	stage.Put("Floor", "Plane", grey, vec3(0), vec3(0), vec3(30));
	stage.Put("Wall", "Cube", grey, vec3(0, 1.5f, -3), vec3(0), vec3(12, 3, 0.2f));
	stage.Put("Pillar", "Cylinder", grey, vec3(-0.6f, 0.75f, 0), vec3(0), vec3(0.3f, 1.5f, 0.3f));
	stage.Put("Ball", "Sphere", grey, vec3(0.8f, 0.9f, -0.5f), vec3(0), vec3(0.6f));
	// Its shadow has to have the holes as well.
	const Entity leaf = stage.Put("Leaf", vec3(-2.4f, 0.95f, -0.5f), vec3(0, 60, 0));
	stage.Scene->Add<MeshRenderer>(leaf, {stage.Id("Showcase/Showcase.gltf", "Mesh", "Leaf"), {}, true});
	stage.SetSky({.Color = vec3(0.03f)});
	stage.Look(vec3(0, 3.2f, 6.5f), vec3(0, 0.7f, -0.5f));

	const Entity lamp = stage.Put("Sun", vec3(0), vec3(-35, -60, 0));
	stage.Scene->Add<DirectionalLight>(lamp);
	CHECK_EQ(CheckAgainstReference("ShadowsOfSun", stage.Picture()), "");
	stage.Scene->Remove<DirectionalLight>(lamp);

	*stage.Scene->TryGet<Transform>(lamp) = {vec3(-3.5f, 3, 2.5f), FromEulerDegrees({-32, -48, 0}), vec3(1)};
	stage.Scene->Add<SpotLight>(lamp, {.Intensity = 120, .Range = 20, .InnerAngle = 25, .OuterAngle = 35});
	CHECK_EQ(CheckAgainstReference("ShadowsOfSpot", stage.Picture()), "");
	stage.Scene->Remove<SpotLight>(lamp);

	*stage.Scene->TryGet<Transform>(lamp) = {vec3(0.1f, 1.1f, 0.5f), quat(1, 0, 0, 0), vec3(1)};
	stage.Scene->Add<PointLight>(lamp, {.Intensity = 15, .Range = 20, .CastsShadows = true});
	CHECK_EQ(CheckAgainstReference("ShadowsOfPoint", stage.Picture()), "");
	CHECK_EQ(stage.Renderer->Statistics().LampShadowMaps, 6);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("What stands between the sun and what the camera sees throws its whole shadow")
{
	// Close to the floor the first shadow map is small, so that all or a part of the box lies outside, towards the sun.
	for (const float height : {1.5f, 5.0f, 20.0f, 80.0f})
	{
		Stage stage;
		SetFloor(stage);
		stage.Put("Box", "Cube", {.Color = vec4(1)}, vec3(0, height * 0.5f, 0), vec3(0), vec3(1, height, 1));
		stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-45, 90, 0)), {.Intensity = 3.14f});
		stage.Eye.Position = vec3(-1.2f, 0.6f, 0); // The light comes from +X, the shadow falls towards -X.
		CHECK_MESSAGE(LightInMiddle(stage.Picture({64, 64})) < 0.01f, height);
		stage.Eye.Position = vec3(-1.2f, 0.6f, 3); // Beside it.
		CHECK_MESSAGE(LightInMiddle(stage.Picture({64, 64})) > 0.5f, height);
		CHECK_EQ(stage.Errors(), 0);
	}
}

TEST_CASE("Every roughness, of metal and of plastic")
{
	Stage stage({"Skies"});
	for (int metal = 0; metal < 2; metal++)
		for (int i = 0; i < 7; i++)
			stage.Put(std::format("Ball{}{}", metal, i).c_str(), "Sphere",
				{.Color = metal ? vec4(0.95f, 0.85f, 0.7f, 1) : vec4(0.1f, 0.25f, 0.6f, 1),
					.Metalness = static_cast<float>(metal),
					.Roughness = static_cast<float>(i) / 6},
				vec3((static_cast<float>(i) - 3) * 1.1f, metal ? 0.6f : -0.6f, 0));
	stage.SetSky({.Texture = stage.Id("Skies/studio_small_09.hdr")});
	stage.Look(vec3(0, 0, 9), vec3(0), 26);
	CHECK_EQ(CheckAgainstReference("Roughness", stage.Picture()), "");
	CHECK_EQ(stage.Errors(), 0);
}

// --- pictures that were worked out ---

TEST_CASE("A white thing in white surroundings cannot be seen")
{
	// Everything that falls on it has to come back, whatever it is made of.
	Stage stage;
	stage.SetSky({.Color = vec3(0.5f)});
	stage.Scene->Add<PostEffects>(stage.Scene->Create("Effects"), Plain());
	const Entity ball = stage.Put("Ball", vec3(0));
	stage.Scene->Add<MeshRenderer>(ball, {BuiltInMesh("Sphere"), {AssetId{}}, true});
	stage.Look(vec3(0, 0, 2), vec3(0));
	for (const float metalness : {0.0f, 1.0f})
		for (const float roughness : {0.0f, 0.2f, 0.5f, 0.8f, 1.0f})
		{
			CAPTURE(metalness);
			CAPTURE(roughness);
			stage.Scene->TryGet<MeshRenderer>(ball)->Materials[0] =
				stage.Add("White", {.Color = vec4(1), .Metalness = metalness, .Roughness = roughness});
			const Image image = stage.Picture({100, 100});
			CHECK_EQ(LightAt(image, 1, 1), doctest::Approx(0.5).epsilon(0.02));
			CHECK_EQ(LightInMiddle(image), doctest::Approx(0.5).epsilon(0.03));
			CHECK_EQ(LightAt(image, 78, 50), doctest::Approx(0.5).epsilon(0.05)); // Close to its edge.
		}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Lights are as bright as their units say")
{
	Stage stage;
	SetFloor(stage);
	const Entity light = stage.Put("Light", vec3(0, 2, 0), vec3(-90, 0, 0));
	const float pi = glm::pi<float>();
	// A matt surface sends back 1/pi of what falls on it to each side.
	stage.Scene->Add<DirectionalLight>(light, {.Intensity = 0.5f * pi});
	CHECK_EQ(LightInMiddle(stage.Picture({64, 64})), doctest::Approx(0.5).epsilon(0.05));
	stage.Scene->TryGet<Transform>(light)->Rotation = FromEulerDegrees({-30, 0, 0});
	CHECK_EQ(LightInMiddle(stage.Picture({64, 64})), doctest::Approx(0.25).epsilon(0.05));
	stage.Scene->Remove<DirectionalLight>(light);

	// A candela two metres away gives a quarter of a lux.
	stage.Scene->Add<PointLight>(light, {.Intensity = 2 * pi, .Range = 1000});
	CHECK_EQ(LightInMiddle(stage.Picture({64, 64})), doctest::Approx(0.5).epsilon(0.05));
	stage.Scene->Remove<PointLight>(light);
	stage.Scene->TryGet<Transform>(light)->Rotation = FromEulerDegrees({-90, 0, 0});
	stage.Scene->Add<SpotLight>(light, {.Intensity = 2 * pi, .Range = 1000});
	CHECK_EQ(LightInMiddle(stage.Picture({64, 64})), doctest::Approx(0.5).epsilon(0.05));
	stage.Scene->Remove<SpotLight>(light);

	stage.SetSky({.Color = vec3(0.25f), .Intensity = 2});
	CHECK_EQ(LightInMiddle(stage.Picture({64, 64})), doctest::Approx(0.5).epsilon(0.05));
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Exposure makes a bright scene and a dark one look alike")
{
	Stage stage;
	stage.Put("Floor", "Plane", {}, vec3(0), vec3(0), vec3(20));
	stage.Put("Ball", "Sphere", {.Color = vec4(0.7f, 0.2f, 0.1f, 1), .Roughness = 0.4f}, vec3(0, 0.5f, 0));
	DirectionalLight& sun = stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-50, 30, 0)));
	Sky sky;
	stage.SetSky(sky);
	PostEffects& effects = stage.Scene->Add<PostEffects>(stage.Scene->Create("Effects"));
	stage.Look(vec3(0, 1.5f, 4), vec3(0, 0.4f, 0));
	const auto brighten = [&](float factor)
	{
		sun.Intensity = 3 * factor;
		sky.Intensity = factor;
		stage.SetSky(sky);
	};
	const Image usual = stage.Picture({160, 90});
	brighten(1024);
	effects.Exposure = -10;
	CHECK_LE(Compare(usual, stage.Picture({160, 90}), 0).Greatest, 1);

	effects.Exposure = 0;
	effects.AutoExposure = true;
	effects.DarkestExposure = -20;
	effects.BrightestExposure = 20;
	const Image bright = stage.Picture({160, 90});
	brighten(1.0f / 64);
	CHECK_LE(Compare(bright, stage.Picture({160, 90}), 3).Share, 0.001); // A pixel at an edge may turn.
	effects.Exposure = -2;
	CHECK_LT(LightInMiddle(stage.Picture({160, 90})), 0.5f * LightInMiddle(bright));
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("What is transparent is mixed from the back to the front")
{
	Stage stage;
	stage.SetSky(Night());
	stage.Scene->Add<PostEffects>(stage.Scene->Create("Effects"), Plain());
	const auto pane = [&](const char* name, vec3 color, float z)
	{
		Material material{.Mode = MaterialMode::Transparent, .IsUnlit = true, .Color = vec4(color, 0.5f)};
		stage.Put(name, "Plane", material, vec3(0, 0, z), vec3(90, 0, 0), vec3(3));
	};
	pane("Near", vec3(0, 1, 0), 1);
	pane("Far", vec3(1, 0, 0), -1);
	pane("Farthest", vec3(0, 0, 1), -2);
	stage.Look(vec3(0, 0, 4), vec3(0));
	const Image image = stage.Picture({64, 64});
	const uint8_t* pixel = image.At(32, 32);
	CHECK_EQ(int(pixel[1]), 188); // Half of it green,
	CHECK_EQ(int(pixel[0]), 137); // a quarter red,
	CHECK_EQ(int(pixel[2]), 99);  // and an eighth blue.
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("The same scene gives the same picture every time")
{
	Stage stage({"Showcase"});
	stage.PutModel("Showcase/Showcase.gltf");
	const Image first = stage.Picture({320, 180});
	CHECK_EQ(Compare(first, stage.Picture({320, 180}), 0).Greatest, 0);
}

// --- what is wrong or unusual ---

TEST_CASE("What is missing is drawn so that nobody overlooks it")
{
	Stage stage;
	stage.Scene->Add<PostEffects>(stage.Scene->Create("Effects"), Plain());
	stage.Look(vec3(0, 0, 3), vec3(0));
	const Entity thing = stage.Put("Thing", vec3(0));
	const auto isMagenta = [&]
	{
		const Image image = stage.Picture({64, 64});
		for (uint32_t x = 24; x < 40; x++) // It is checkered.
			if (image.At(x, 32)[0] == 255 && image.At(x, 32)[1] == 0 && image.At(x, 32)[2] == 255)
				return true;
		return false;
	};
	Log::SetEcho(false);
	stage.Scene->Add<MeshRenderer>(thing, {AssetId{0x1234}, {}, true}); // No such mesh.
	CHECK(isMagenta());
	*stage.Scene->TryGet<MeshRenderer>(thing) = {BuiltInMesh("Cube"), {AssetId{0x1234}}, true}; // No such material.
	CHECK(isMagenta());
	Material material;
	material.ColorTexture = AssetId{0x1234}; // No such texture.
	stage.Scene->TryGet<MeshRenderer>(thing)->Materials = {stage.Add("Broken", material)};
	CHECK(isMagenta());
	stage.Scene->TryGet<MeshRenderer>(thing)->Materials = {};
	CHECK_FALSE(isMagenta());

	stage.SetSky({.Texture = AssetId{0x1234}});
	CHECK_GT(int(stage.Picture({64, 64}).At(1, 1)[0]), 200);
	Log::SetEcho(true);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Materials and textures that change are drawn anew")
{
	Stage stage;
	stage.SetSky(Night());
	stage.Scene->Add<PostEffects>(stage.Scene->Create("Effects"), Plain());
	stage.Look(vec3(0, 0, 3), vec3(0));
	const auto paint = [&](uint8_t red, uint8_t green)
	{
		Image image(4, 4);
		for (size_t i = 0; i < image.Pixels.size(); i += 4)
		{
			const uint8_t pixel[4] = {red, green, 0, 255};
			std::copy_n(pixel, 4, image.Pixels.data() + i);
		}
		REQUIRE(SavePng(stage.Folder / "Paint.png", image).IsOk());
		stage.Assets.Refresh();
	};
	paint(255, 0);
	Material material{.IsUnlit = true};
	material.ColorTexture = stage.Id("Paint.png");
	stage.Put("Cube", "Cube", material, vec3(0));
	const auto middle = [&]
	{
		const Image image = stage.Picture({32, 32});
		return std::pair(int(image.At(16, 16)[0]), int(image.At(16, 16)[1]));
	};
	CHECK_EQ(middle(), std::pair(255, 0));
	paint(0, 255);
	CHECK_EQ(middle(), std::pair(0, 255));
	material.Color = vec4(0, 0, 0, 1);
	stage.Add("Cube", material);
	CHECK_EQ(middle(), std::pair(0, 0));
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Pictures of any size, and scenes with nothing in them")
{
	Stage stage;
	for (const uvec2 size : {uvec2(1, 1), uvec2(3, 2), uvec2(31, 17), uvec2(33, 200), uvec2(500, 7)})
	{
		const Image image = stage.Picture(size);
		CHECK_EQ(image.Width, size.x);
		CHECK_EQ(image.Height, size.y);
	}
	stage.Put("Flat", "Cube", {}, vec3(0), vec3(0), vec3(1, 0, 1));
	stage.Put("Nowhere", "Cube", {}, vec3(std::numeric_limits<float>::quiet_NaN()));
	stage.Scene->Add<PointLight>(stage.Put("Light", vec3(0)), {.CastsShadows = true});
	stage.Look(vec3(0, 1, 3), vec3(0));
	stage.Picture({31, 17});
	stage.Look(vec3(0, 1e6f, 0), vec3(1, 0, 0)); // Far away from everything.
	stage.Picture({64, 64});
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("More lamps with shadows than there is room for")
{
	Stage stage;
	stage.Put("Floor", "Plane", {}, vec3(0), vec3(0), vec3(40));
	for (int i = 0; i < 200; i++)
		stage.Scene->Add<PointLight>(
			stage.Put("Lamp", vec3((i % 20) * 2 - 20, 0.5f, (i / 20) * 2 - 10)), {.Range = 3, .CastsShadows = i < 10});
	stage.Look(vec3(0, 20, 20), vec3(0));
	const Image image = stage.Picture({320, 180});
	const RenderStatistics& statistics = stage.Renderer->Statistics();
	CHECK_EQ(statistics.Lamps, 200);
	CHECK_EQ(statistics.LampShadowMaps, 24);
	CHECK_EQ(statistics.LampsWithoutTheirShadow, 6);
	CHECK_GT(LightInMiddle(image), 0.1f);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_SUITE_END();
