#include "Engine/Math/Math.h"

#include <doctest/doctest.h>

#include <cmath>

using namespace Engine;

TEST_SUITE_BEGIN("Math");

TEST_CASE("Projected depth is 1 at the near plane and falls towards 0")
{
	const mat4 projection = PerspectiveReversed(glm::radians(60.0f), 16.0f / 9.0f, 0.1f);
	const auto depth = [&](float distance)
	{
		const vec4 clip = projection * vec4(0, 0, -distance, 1);
		return clip.z / clip.w;
	};
	CHECK_EQ(depth(0.1f), doctest::Approx(1));
	CHECK_EQ(depth(1), doctest::Approx(0.1));
	CHECK_GT(depth(100000), 0);
	CHECK_LT(depth(100000), depth(1000));
}

TEST_CASE("What is up and to the right stays there, ahead along -Z")
{
	const mat4 projection = PerspectiveReversed(glm::radians(90.0f), 2, 0.1f);
	const vec4 clip = projection * vec4(2, 1, -1, 1); // The upper right corner at 90 degrees and twice as wide as high.
	CHECK_EQ(clip.x / clip.w, doctest::Approx(1));
	CHECK_EQ(clip.y / clip.w, doctest::Approx(1));
	CHECK_GT(clip.w, 0);
}

TEST_CASE("Degrees turn around Z first, then X, then Y")
{
	const vec3 ahead(0, 0, -1), up(0, 1, 0);
	const auto isNear = [](vec3 a, vec3 b) { return glm::distance(a, b) < 1e-5f; };
	CHECK(isNear(FromEulerDegrees({0, 90, 0}) * ahead, {-1, 0, 0})); // Yaw: to the left.
	CHECK(isNear(FromEulerDegrees({90, 0, 0}) * ahead, {0, 1, 0}));  // Pitch: upwards.
	CHECK(isNear(FromEulerDegrees({0, 0, 90}) * up, {-1, 0, 0}));    // Roll: counter-clockwise as seen from behind.
	CHECK(isNear(FromEulerDegrees({30, 90, 0}) * ahead, {-std::cos(glm::radians(30.0f)), 0.5f, 0}));
}

TEST_CASE("A rotation survives the way through degrees, straight up included")
{
	for (float x = -90; x <= 90; x += 15)
		for (float y = -180; y <= 180; y += 30)
			for (float z = -180; z <= 180; z += 30)
			{
				const quat rotation = FromEulerDegrees({x, y, z});
				const vec3 degrees = ToEulerDegrees(rotation);
				const quat back = FromEulerDegrees(degrees);
				CHECK_GT(std::abs(glm::dot(rotation, back)), 0.99999f);
				if (std::abs(x) == 90)
					CHECK_EQ(degrees.z, 0);
			}
	const vec3 degrees = ToEulerDegrees(FromEulerDegrees({10, 20, 30}));
	CHECK_EQ(degrees.x, doctest::Approx(10));
	CHECK_EQ(degrees.y, doctest::Approx(20));
	CHECK_EQ(degrees.z, doctest::Approx(30));
}

TEST_CASE("A matrix is taken apart into the placement it was made of")
{
	const auto isSame = [](const Placement& placement)
	{
		const mat4 matrix = ToMatrix(placement);
		const Placement found = FromMatrix(matrix);
		const mat4 back = ToMatrix(found);
		float worst = std::abs(glm::length(found.Rotation) - 1);
		for (int i = 0; i < 4; i++)
			worst = std::max(worst, glm::distance(matrix[i], back[i]));
		return worst < 1e-4f;
	};
	const quat rotation = FromEulerDegrees({20, 130, -70});
	CHECK(isSame({{1, 2, 3}, rotation, {1, 1, 1}}));
	CHECK(isSame({{1, 2, 3}, rotation, {0.5f, 2, 30}}));
	CHECK(isSame({{1, 2, 3}, rotation, {1, -2, 3}})); // Mirrored.
	CHECK(isSame({{1, 2, 3}, rotation, {-1, -2, -3}}));
	for (const vec3 flat :
		{vec3(0, 1, 2), vec3(1, 0, 2), vec3(1, 2, 0), vec3(0, 0, 1), vec3(0, 1, 0), vec3(1, 0, 0), vec3(0)})
		CHECK(isSame({{1, 2, 3}, rotation, flat}));
}

TEST_CASE("Looking along a direction keeps the upper side up")
{
	for (const vec3 direction : {vec3(0, 0, -1), vec3(3, 2, 1), vec3(-1, 0, 5), vec3(0, 7, 0), vec3(0, -2, 0)})
	{
		const quat rotation = LookRotation(direction);
		CHECK_LT(glm::distance(rotation * vec3(0, 0, -1), glm::normalize(direction)), 1e-5f);
		CHECK_GE((rotation * vec3(0, 1, 0)).y, -1e-5f);
		CHECK_LT(std::abs((rotation * vec3(1, 0, 0)).y), 1e-5f);
	}
	CHECK_LT(glm::distance(LookRotation(vec3(0, -1, 0)) * vec3(0, 1, 0), vec3(0, 0, -1)), 1e-5f);
}

TEST_SUITE_END();
