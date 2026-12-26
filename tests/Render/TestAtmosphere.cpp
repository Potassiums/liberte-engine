#include "Engine/Assets/BuiltIn.h"
#include "Engine/Sky/Daylight.h"
#include "Render/ReferenceImage.h"
#include "Render/Stage.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace Engine;
using Tests::CheckAgainstReference;
using Tests::Stage;

TEST_SUITE_BEGIN("Atmosphere");

namespace
{

Atmosphere& SetAtmosphere(Stage& stage, const Atmosphere& atmosphere)
{
	Atmosphere* found = nullptr;
	stage.Scene->Each<Atmosphere>([&](Entity, Atmosphere& one) { found = &one; });
	return (found ? *found : stage.Scene->Add<Atmosphere>(stage.Scene->Create("Atmosphere"))) = atmosphere;
}

// A plain with a few things close by and rows of towers up to six kilometres away.
void SetLandscape(Stage& stage)
{
	const Material ground{.Color = vec4(0.20f, 0.19f, 0.15f, 1), .Roughness = 0.95f};
	const Material stone{.Color = vec4(0.45f, 0.43f, 0.40f, 1), .Roughness = 0.9f};
	stage.Put("Ground", "Plane", ground, vec3(0), vec3(0), vec3(20000));
	stage.Put("White", "Sphere", {.Color = vec4(0.9f, 0.9f, 0.9f, 1), .Roughness = 0.9f}, vec3(-1.6f, 0.6f, -5),
		vec3(0), vec3(1.2f));
	stage.Put("Mirror", "Sphere", {.Color = vec4(0.95f, 0.95f, 0.95f, 1), .Metalness = 1, .Roughness = 0.05f},
		vec3(0, 0.6f, -5), vec3(0), vec3(1.2f));
	stage.Put("Red", "Cube", {.Color = vec4(0.7f, 0.08f, 0.05f, 1), .Roughness = 0.5f}, vec3(1.7f, 0.6f, -5.4f),
		vec3(0, 30, 0), vec3(1.2f));
	const AssetId stoneId = stage.Add("Stone.material", stone);
	const auto tower = [&](vec3 at, vec3 size)
	{
		stage.Scene->Add<MeshRenderer>(
			stage.Put("Tower", at + vec3(0, size.y * 0.5f, 0), vec3(0), size), {BuiltInMesh("Cube"), {stoneId}, true});
	};
	for (int i = 0; i < 7; i++)
	{
		const float away = 40 * std::exp2(static_cast<float>(i) * 1.2f);
		for (int side = -1; side <= 1; side += 2)
			tower(vec3(static_cast<float>(side) * (away * 0.32f + 3), 0, -away),
				vec3(away * 0.07f, away * 0.22f, away * 0.07f));
	}
	stage.Eye.Position = vec3(0, 1.7f, 0);
	stage.Eye.Rotation = FromEulerDegrees({9, 0, 0});
	stage.Eye.Lens.FieldOfView = 65;
}

vec3 LightAt(const Image& image, uint32_t x, uint32_t y)
{
	vec3 light;
	for (int i = 0; i < 3; i++)
	{
		const float value = static_cast<float>(image.At(x, y)[static_cast<size_t>(i)]) / 255;
		light[i] = value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
	}
	return light;
}

// What the renderer has worked out itself, without what makes a picture of it.
void ShowLightAsItIs(Stage& stage)
{
	stage.Scene->Add<PostEffects>(
		stage.Scene->Create("Effects"), {.Tone = Tonemapper::None, .Bloom = 0, .Occlusion = 0, .AntiAliasing = false});
}

// How far two pictures are apart, of 255, on average.
double Apart(const Image& a, const Image& b)
{
	double sum = 0;
	for (uint32_t y = 0; y < a.Height; y++)
		for (uint32_t x = 0; x < a.Width; x++)
			for (size_t i = 0; i < 3; i++)
				sum += std::abs(static_cast<int>(a.At(x, y)[i]) - static_cast<int>(b.At(x, y)[i]));
	return sum / (3.0 * a.Width * a.Height);
}

} // namespace

TEST_CASE("The hours of a day look as they were accepted")
{
	Stage stage;
	SetLandscape(stage);
	// West ahead, so that the sun sets there.
	Atmosphere atmosphere{.North = -90, .MoonFollowsDate = false};
	const auto check = [&](const char* name)
	{
		SetAtmosphere(stage, atmosphere);
		CHECK_EQ(CheckAgainstReference(name, stage.Picture({800, 450}), stage.WithTextures()), "");
	};
	const auto withSunAt = [&](float height) { atmosphere.Time = TimeOfSun(atmosphere, height, true); };
	atmosphere.Time = 12;
	check("SkyNoon");
	withSunAt(5);
	check("SkyEvening");
	withSunAt(1);
	check("SkySunset");
	withSunAt(-4);
	check("SkyDusk");
	atmosphere.Time = 23.5;
	atmosphere.MoonPhase = 0.42f;
	atmosphere.MoonBehind = 360 * 0.42f;
	check("SkyMoonlight");
	atmosphere.Month = 8;
	atmosphere.MoonPhase = 0;
	atmosphere.MoonBehind = 0;
	stage.Eye.Rotation = FromEulerDegrees({40, 20, 0});
	stage.Eye.Lens.FieldOfView = 80;
	check("SkyStars");
	atmosphere.Time = 14;
	atmosphere.Haze = 20;
	stage.Eye.Rotation = FromEulerDegrees({9, 0, 0});
	check("SkyMist");
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("The sky that is drawn is the one whose light was worked out")
{
	Stage stage;
	ShowLightAsItIs(stage);
	stage.Eye.Lens.FieldOfView = 2;
	DaylightMaker maker;
	for (const float sunHeight : {50.0f, 8.0f, -3.0f})
	{
		Atmosphere atmosphere{.MilkyWay = 0, .Clouds = 0};
		atmosphere.Time = TimeOfSun(atmosphere, sunHeight, true);
		atmosphere.Stars = 0;
		SetAtmosphere(stage, atmosphere);
		const Daylight& day = maker.Of(atmosphere);
		for (const float height : {10.0f, 35.0f, 80.0f})
			for (const float beside : {60.0f, 180.0f})
			{
				const vec3 direction = DirectionInSky(height, day.At.SunBearing + beside, atmosphere.North);
				stage.Eye.Rotation = LookRotation(direction);
				const vec3 seen = LightAt(stage.Picture({16, 16}), 8, 8);
				vec3 expected =
					maker.Tables().SkyIn(direction, day.At.ToSun, 60, atmosphere.HazeGlow) * day.Moment.SunLight;
				// As Soften of AirTables.hlsli.
				const float strength = 0.5f * glm::dot(expected, vec3(0.2126f, 0.7152f, 0.0722f)) +
									   0.5f * std::max({expected.r, expected.g, expected.b});
				expected *= day.Moment.Brightest * (1 - std::exp(-strength / day.Moment.Brightest)) / strength;
				INFO("sun at ", sunHeight, ", looking ", height, " degrees up, ", beside, " beside it");
				for (int i = 0; i < 3; i++)
					CHECK_LT(std::abs(seen[i] - expected[i]), 0.12f * expected[i] + 0.004f);
			}
	}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Sun and moon stand where they are, as large as they are, and lit from the right side")
{
	Stage stage;
	ShowLightAsItIs(stage);
	Atmosphere atmosphere{.Time = 15, .SunSize = 4, .MoonSize = 4, .MoonFollowsDate = false, .Stars = 0, .Clouds = 0};
	atmosphere.HazeGlow = 0;
	const auto bright = [&](vec3 toward, float limit)
	{
		stage.Eye.Rotation = LookRotation(toward);
		stage.Eye.Lens.FieldOfView = 4;
		SetAtmosphere(stage, atmosphere);
		const Image image = stage.Picture({200, 200});
		int count = 0;
		vec2 middle(0.0f);
		for (uint32_t y = 0; y < 200; y++)
			for (uint32_t x = 0; x < 200; x++)
				if (LightAt(image, x, y).g > limit)
				{
					count++;
					middle += vec2(x, y) - 99.5f;
				}
		return std::pair(static_cast<float>(count), middle / static_cast<float>(std::max(count, 1)));
	};
	// Of the picture's 4 degrees each has 2.13.
	const float disc = 0.785f * 106 * 106;
	const auto [sun, sunMiddle] = bright(HeavensOf(atmosphere).ToSun, 0.99f);
	CHECK_EQ(sun, doctest::Approx(disc).epsilon(0.1));
	CHECK_LT(glm::length(sunMiddle), 2);

	atmosphere.Time = 0;
	atmosphere.MoonPhase = 0.5f;
	const auto [full, fullMiddle] = bright(HeavensOf(atmosphere).ToMoon, 0.3f);
	CHECK_EQ(full, doctest::Approx(disc).epsilon(0.1));
	CHECK_LT(glm::length(fullMiddle), 3);
	// Growing, it is lit from where the sun went down: from the right, as seen from the north.
	atmosphere.Time = 20.7;
	atmosphere.MoonPhase = 0.25f;
	atmosphere.MoonBehind = 90;
	const auto [half, halfMiddle] = bright(HeavensOf(atmosphere).ToMoon, 0.3f);
	CHECK_EQ(half, doctest::Approx(disc / 2).epsilon(0.15));
	CHECK_GT(halfMiddle.x, 12);
	// The other half, and a crescent, at the same place.
	atmosphere.MoonPhase = 0.75f;
	const auto [other, otherMiddle] = bright(HeavensOf(atmosphere).ToMoon, 0.3f);
	CHECK_EQ(other, doctest::Approx(half).epsilon(0.05));
	CHECK_LT(otherMiddle.x, -12);
	atmosphere.MoonPhase = 0.12f;
	const auto [crescent, crescentMiddle] = bright(HeavensOf(atmosphere).ToMoon, 0.1f);
	CHECK_GT(crescent, 0.03f * disc);
	CHECK_LT(crescent, 0.2f * disc);
	CHECK_GT(crescentMiddle.x, halfMiddle.x);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Haze dims what is far away as the air's loss says, and fades it into the sky")
{
	Stage stage;
	ShowLightAsItIs(stage);
	Atmosphere atmosphere{.Time = 12, .Haze = 3, .SunIntensity = 2, .Clouds = 0};
	const float loss = Shaders::AirAt(MixOf(atmosphere), Shaders::EyeHeight).Loss.g;
	stage.Eye.Position = vec3(0);
	// The left half of the picture black, the right half white: what lies between them is how much comes through.
	const Material black{.IsUnlit = true, .Color = vec4(0, 0, 0, 1)};
	const Material white{.IsUnlit = true, .Color = vec4(0.5f, 0.5f, 0.5f, 1)};
	const auto look = [&](float away)
	{
		SetAtmosphere(stage, atmosphere);
		const vec3 size(2 * away, 4 * away, 0.1f);
		const Entity left = stage.Put("Black", "Cube", black, vec3(-away, 0, -away), vec3(0), size);
		const Entity right = stage.Put("White", "Cube", white, vec3(away, 0, -away), vec3(0), size);
		const Image image = stage.Picture({64, 64});
		stage.Scene->Destroy(left);
		stage.Scene->Destroy(right);
		const vec3 dark = LightAt(image, 28, 32), light = LightAt(image, 35, 32);
		return std::pair((light.g - dark.g) / 0.5f, dark);
	};
	for (const float away : {30.0f, 500.0f, 3000.0f})
		CHECK_EQ(look(away).first, doctest::Approx(std::exp(-loss * away * 0.001f)).epsilon(0.015));
	// There is more of it on the way, but the sky stays as it is.
	const vec3 sky = LightAt(stage.Picture({64, 64}), 32, 30);
	atmosphere.Distance = 6;
	CHECK_EQ(look(500).first, doctest::Approx(std::exp(-loss * 3)).epsilon(0.015));
	CHECK_LT(glm::distance(LightAt(stage.Picture({64, 64}), 32, 30), sky), 0.002f);
	atmosphere.Distance = 100;
	const auto [through, dark] = look(1000);
	CHECK_LT(through, 0.01f);
	CHECK_LT(glm::distance(dark, sky), 0.06f * glm::length(sky));

	// None at all, and a camera without a vanishing point.
	atmosphere.Distance = 0;
	CHECK_EQ(look(3000).first, doctest::Approx(1).epsilon(0.005));
	atmosphere.Distance = 6;
	stage.Eye.Lens.Kind = Projection::Orthographic;
	stage.Eye.Lens.Height = 100;
	CHECK_EQ(look(500).first, doctest::Approx(std::exp(-loss * 3)).epsilon(0.015));
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("While the clock runs no picture jumps")
{
	Stage stage;
	SetLandscape(stage);
	Atmosphere atmosphere{
		.Speed = 60, .North = -90, .MoonFollowsDate = false, .MoonPhase = 0.45f, .MoonBehind = 162, .Clouds = 0.6f};
	struct Part
	{
		const char* Name;
		float From; // The height of the sun.
		int Pictures;
	};
	// Half a minute of the day from one picture to the next. The moon rises soon after sunset and lights the night.
	for (const Part part : {Part{"sunset to moonlight", 4, 180}, Part{"midnight", -21, 40}})
	{
		atmosphere.Time = TimeOfSun(atmosphere, part.From, true);
		SetAtmosphere(stage, atmosphere);
		std::vector<Image> last;
		double worstChange = 0, worstJump = 0;
		for (int i = 0; i < part.Pictures; i++)
		{
			stage.Scene->Each<Atmosphere>([&](Entity, Atmosphere& one) { MoveClock(one, 0.5 / 60); });
			Image now = stage.Picture({160, 90});
			if (last.size() == 2)
			{
				const double change = Apart(now, last[1]);
				worstChange = std::max(worstChange, change);
				worstJump = std::max(worstJump, std::abs(change - Apart(last[1], last[0])));
				last.erase(last.begin());
			}
			last.push_back(std::move(now));
		}
		INFO(part.Name);
		CHECK_LT(worstChange, 2);
		CHECK_LT(worstJump, 0.5);
	}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("An atmosphere takes the place of a sky and a sun, and gives it back")
{
	Stage stage;
	SetLandscape(stage);
	stage.SetSky({.Color = vec3(0.4f, 0.5f, 0.7f)});
	const Entity sun = stage.Put("Sun", vec3(0), vec3(-50, 30, 0));
	stage.Scene->Add<DirectionalLight>(sun, {.Intensity = 3});
	const Image before = stage.Picture({320, 180});
	Atmosphere atmosphere{.Time = 17, .North = -90};
	SetAtmosphere(stage, atmosphere);
	const Image with = stage.Picture({320, 180});
	CHECK_GT(Apart(before, with), 5);

	// The same whatever there was before, to the last bit.
	atmosphere.Time = 20;
	SetAtmosphere(stage, atmosphere);
	stage.Picture({320, 180});
	atmosphere.Time = 17;
	SetAtmosphere(stage, atmosphere);
	CHECK_EQ(Apart(stage.Picture({320, 180}), with), 0);
	stage.Scene->Remove<DirectionalLight>(sun);
	CHECK_EQ(Apart(stage.Picture({320, 180}), with), 0);
	stage.Scene->Add<DirectionalLight>(sun, {.Intensity = 3});

	std::vector<Entity> skies;
	stage.Scene->Each<Atmosphere>([&](Entity entity, Atmosphere&) { skies.push_back(entity); });
	stage.Scene->Destroy(skies.at(0));
	CHECK_EQ(Apart(stage.Picture({320, 180}), before), 0);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Every setting can be drawn at its limits, and leaves nothing behind")
{
	Stage stage;
	SetLandscape(stage);
	const Atmosphere usual{.Time = 17, .North = -90};
	const auto draw = [&](const Atmosphere& atmosphere)
	{
		SetAtmosphere(stage, atmosphere);
		return stage.Picture({160, 90});
	};
	const auto brightnessOf = [](const Image& image)
	{
		const Image black(image.Width, image.Height);
		return Apart(image, black);
	};
	const Image before = draw(usual);
	CHECK_EQ(brightnessOf(draw({.Time = 17, .SunIntensity = 0})), 0);
	CHECK_EQ(brightnessOf(draw({.Time = 17, .Color = vec3(0)})), 0);
	// Without air the sky is black at noon, and the ground is not.
	const Image space = draw({.Time = 12, .Air = 0, .Haze = 0, .Ozone = 0, .Clouds = 0});
	CHECK_LT(LightAt(space, 10, 5).b, 0.001f);
	CHECK_GT(LightAt(space, 10, 80).g, 0.1f);
	for (const double time : {0.0, 12.0, 24.0})
		for (const float latitude : {-90.0f, 0.0f, 90.0f})
		{
			Atmosphere most{.Time = time,
				.Latitude = latitude,
				.Air = 8,
				.Haze = 30,
				.HazeGlow = 0.95f,
				.Ozone = 8,
				.Distance = 1000,
				.GroundColor = vec3(1),
				.SunSize = 50,
				.MoonIntensity = 100,
				.MoonSize = 50,
				.Stars = 20,
				.MilkyWay = 20,
				.Clouds = 1};
			CHECK_GT(brightnessOf(draw(most)), 1);
			most.Adaptation = 0;
			draw(most);
		}
	CHECK_EQ(Apart(draw(usual), before), 0);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_SUITE_END();
