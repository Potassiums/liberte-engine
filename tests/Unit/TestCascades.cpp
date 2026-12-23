#include "Engine/Render/Cascades.h"

#include <doctest/doctest.h>

using namespace Engine;

TEST_SUITE_BEGIN("Render");

static RenderCamera CameraAt(vec3 position, vec3 degrees)
{
	RenderCamera camera;
	camera.Position = position;
	camera.Rotation = FromEulerDegrees(degrees);
	return camera;
}

static bool Covers(const ShadowMap& map, vec3 place)
{
	const vec4 clip = map.ClipFromWorld * vec4(place, 1);
	return std::abs(clip.x) < clip.w && std::abs(clip.y) < clip.w && clip.z >= 0 && clip.z <= clip.w;
}

TEST_CASE("Whatever the camera sees lies in one of the sun's shadow maps")
{
	const float aspect = 16.0f / 9;
	for (const Projection kind : {Projection::Perspective, Projection::Orthographic})
		for (const vec3 direction : {vec3(-0.4f, -0.7f, -0.5f), vec3(0, -1, 0), vec3(1, 0, 0)})
		{
			RenderCamera camera = CameraAt({3, 2, 5}, {-20, 30, 10});
			camera.Lens.Kind = kind;
			const auto maps = FitCascades(camera, aspect, glm::normalize(direction), 100, 2048);
			for (const float depth : {0.2f, 0.5f, 1.0f, 3.0f, 10.0f, 30.0f, 99.0f})
				for (const vec2 side : {vec2(0, 0), vec2(1, 1), vec2(-1, 1), vec2(1, -1)})
				{
					const float high = kind == Projection::Perspective ? std::tan(glm::radians(30.0f)) * depth : 5.0f;
					const vec3 place =
						camera.Position + camera.Rotation * vec3(side.x * high * aspect, side.y * high, -depth);
					CHECK_MESSAGE(
						std::ranges::any_of(maps, [&](const ShadowMap& map) { return Covers(map, place); }), depth);
				}
			for (size_t i = 1; i < maps.size(); i++)
				CHECK_GE(maps[i].TexelSize, maps[i - 1].TexelSize);
			const vec4 near = maps[1].ClipFromWorld * vec4(camera.Position - direction, 1);
			const vec4 far = maps[1].ClipFromWorld * vec4(camera.Position + direction, 1);
			CHECK_LT(near.z, far.z); // What is closer to the sun hides what is behind it.
		}
}

TEST_CASE("The sun's shadows stay still while the camera moves and turns")
{
	// Every place in the world has to keep its position within a texel, or edges would crawl.
	const vec3 direction = glm::normalize(vec3(-0.4f, -0.7f, -0.5f)), place(1.234f, 0.5f, -3.21f);
	const auto within = [&](const ShadowMap& map)
	{
		const vec2 texel = vec2(map.ClipFromWorld * vec4(place, 1)) * 1024.0f;
		return texel - glm::floor(texel);
	};
	const auto before = FitCascades(CameraAt({3, 2, 5}, {-20, 30, 0}), 1.6f, direction, 60, 2048);
	for (int step = 1; step < 40; step++)
	{
		const float t = static_cast<float>(step);
		const auto after =
			FitCascades(CameraAt({3 + t * 0.137f, 2 + t * 0.021f, 5 - t * 0.093f}, {-20 + t, 30 - t * 3, 0}), 1.6f,
				direction, 60, 2048);
		for (size_t i = 0; i < after.size(); i++)
		{
			CHECK_EQ(after[i].TexelSize, before[i].TexelSize);
			const vec2 moved = glm::abs(within(after[i]) - within(before[i]));
			CHECK_LT(std::max(std::min(moved.x, 1 - moved.x), std::min(moved.y, 1 - moved.y)), 0.02f);
		}
	}
}

TEST_CASE("The six maps of a point light see everything around it")
{
	RenderLight light;
	light.Kind = RenderLight::LightKind::Point;
	light.Position = {1, 2, 3};
	light.Range = 10;
	std::array<ShadowMap, 6> maps;
	for (int side = 0; side < 6; side++)
		maps[static_cast<size_t>(side)] = PointShadow(light, side, 1024);
	for (int x = -2; x <= 2; x++)
		for (int y = -2; y <= 2; y++)
			for (int z = -2; z <= 2; z++)
			{
				const vec3 away(x, y, z), size = glm::abs(away);
				if (away == vec3(0))
					continue;
				// The map the shader chooses: by the longest axis, and + before -.
				const int axis = size.x >= size.y && size.x >= size.z ? 0 : size.y >= size.z ? 1 : 2;
				const int side = axis * 2 + (away[axis] < 0 ? 1 : 0);
				CHECK(Covers(maps[static_cast<size_t>(side)], light.Position + away));
				CHECK_FALSE(Covers(maps[static_cast<size_t>(side ^ 1)], light.Position + away));
			}
}

TEST_CASE("A spot light's map holds its cone")
{
	RenderLight light;
	light.Kind = RenderLight::LightKind::Spot;
	light.Direction = glm::normalize(vec3(1, -1, 0.5f));
	light.OuterAngle = glm::radians(30.0f);
	light.Range = 8;
	const ShadowMap map = SpotShadow(light, 1024);
	CHECK(Covers(map, light.Direction * 7.0f));
	const vec3 side = glm::normalize(glm::cross(light.Direction, vec3(0, 1, 0)));
	CHECK(Covers(map, light.Direction * 5.0f + side * 5.0f * std::tan(glm::radians(29.9f))));
	CHECK_FALSE(Covers(map, light.Direction * 9.0f));
	CHECK_FALSE(Covers(map, light.Direction * -1.0f));
}

TEST_SUITE_END();
