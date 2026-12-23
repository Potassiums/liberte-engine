#include "Engine/Math/Math.h"

#include <doctest/doctest.h>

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

TEST_SUITE_END();
