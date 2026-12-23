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

TEST_CASE("Degrees of a steady turn change steadily, straight up included")
{
	const quat start = FromEulerDegrees({80, 0, 0});
	for (const vec3 axis : {vec3(1, 0, 0), vec3(0, 1, 0), glm::normalize(vec3(1, 2, -1))})
	{
		vec3 last(80, 0, 0);
		for (int degree = 1; degree <= 800; degree++)
		{
			const quat rotation = start * glm::angleAxis(glm::radians(static_cast<float>(degree)), axis);
			const vec3 now = ToEulerDegrees(rotation, last);
			CAPTURE(degree);
			CHECK_GT(std::abs(glm::dot(FromEulerDegrees(now), rotation)), 0.99999f);
			if (axis.x == 1)
				CHECK_LT(glm::distance(now, vec3(80 + degree, 0, 0)), 0.05f);
			last = now;
		}
	}
}

TEST_CASE("Rotations are mixed along the shortest way, at an even speed")
{
	const auto turned = [](float degrees) { return glm::angleAxis(glm::radians(degrees), vec3(0, 1, 0)); };
	for (const float whole : {1.0f, 15.0f, 40.0f, 179.0f})
		for (const float share : {0.0f, 0.2f, 0.5f, 1.0f})
		{
			CAPTURE(whole);
			const quat mixed = MixRotations(turned(0), -turned(whole), share);
			CHECK_LT(std::abs(std::abs(ToEulerDegrees(mixed).y) - whole * share), 0.01f);
		}
	CHECK_EQ(std::abs(ToEulerDegrees(MixRotations(turned(10), turned(350), 0.5f)).y), doctest::Approx(0).epsilon(0.01));
}

TEST_CASE("Placing matrices are made and multiplied as any others")
{
	const quat turn = FromEulerDegrees({20, 130, -70});
	const mat4 a = ToMatrix({{1, 2, 3}, turn, {0.5f, 2, 3}});
	const mat4 same =
		glm::translate(mat4(1.0f), vec3(1, 2, 3)) * glm::mat4_cast(turn) * glm::scale(mat4(1.0f), vec3(0.5f, 2, 3));
	for (int i = 0; i < 4; i++)
		CHECK_LT(glm::distance(a[i], same[i]), 1e-5f);
	const mat4 b = ToMatrix({{-4, 0, 1}, FromEulerDegrees({-60, 10, 5}), {1, -1, 1}});
	for (int i = 0; i < 4; i++)
		CHECK_LT(glm::distance(MultiplyPlaces(a, b)[i], (a * b)[i]), 1e-5f);
}

TEST_SUITE_END();
