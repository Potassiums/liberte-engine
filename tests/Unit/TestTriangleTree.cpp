#include "Engine/Math/TriangleTree.h"

#include <doctest/doctest.h>

#include <random>

using namespace Engine;

TEST_SUITE_BEGIN("Math");

TEST_CASE("A ray hits a triangle from the sides that count")
{
	const vec3 a(0, 0, 0), b(1, 0, 0), c(0, 1, 0); // Its front looks along +Z.
	const Ray front{{0.25f, 0.25f, 3}, {0, 0, -1}}, back{{0.25f, 0.25f, -3}, {0, 0, 2}};
	const std::optional<RayHit> hit = HitTriangle(front, a, b, c, HitSides::Both);
	REQUIRE(hit);
	CHECK_EQ(hit->Distance, doctest::Approx(3));
	CHECK(hit->IsFront);
	CHECK(HitTriangle(front, a, b, c, HitSides::Front));
	CHECK_FALSE(HitTriangle(front, a, b, c, HitSides::Back));
	const std::optional<RayHit> behind = HitTriangle(back, a, b, c, HitSides::Back);
	REQUIRE(behind);
	CHECK_EQ(behind->Distance, doctest::Approx(1.5)); // Counted in the length of the direction.
	CHECK_FALSE(behind->IsFront);

	CHECK_FALSE(HitTriangle({{0.75f, 0.75f, 3}, {0, 0, -1}}, a, b, c, HitSides::Both)); // Beside it.
	CHECK_FALSE(HitTriangle({{0.25f, 0.25f, 3}, {0, 0, 1}}, a, b, c, HitSides::Both));  // Away from it.
	CHECK_FALSE(HitTriangle({{0.25f, 0.25f, 0}, {1, 0, 0}}, a, b, c, HitSides::Both));  // Along it.
	CHECK_FALSE(HitTriangle(front, a, a, a, HitSides::Both));                           // No triangle at all.
}

TEST_CASE("A ray enters and leaves a box, or misses it")
{
	const Bounds box{vec3(-1), vec3(1)};
	float enter = 0, leave = 0;
	CHECK(HitBox({{0, 0, 5}, {0, 0, -2}}, box, enter, leave));
	CHECK_EQ(enter, doctest::Approx(2));
	CHECK_EQ(leave, doctest::Approx(3));
	CHECK(HitBox({{0, 0, 0}, {0, 1, 0}}, box, enter, leave));
	CHECK_EQ(enter, 0);
	CHECK_FALSE(HitBox({{2, 0, 5}, {0, 0, -1}}, box, enter, leave));
	CHECK_FALSE(HitBox({{0, 0, 5}, {0, 0, 1}}, box, enter, leave));
	CHECK_FALSE(HitBox({{0, 0, 5}, {0, 0, -1}}, Bounds(), enter, leave));
	CHECK(HitBox({{0, 5, 0}, {0, -1, 0}}, Bounds{{-1, 0, -1}, {1, 0, 1}}, enter, leave)); // Flat.
	CHECK_EQ(enter, doctest::Approx(5));
}

TEST_CASE("The tree finds what trying every triangle finds")
{
	std::mt19937 random(11);
	std::uniform_real_distribution<float> any(-1, 1);
	const auto point = [&] { return vec3(any(random), any(random), any(random)); };
	std::vector<vec3> positions;
	std::vector<uint32_t> indices;
	for (int i = 0; i < 1000; i++)
	{
		const vec3 middle = point() * 10.0f;
		for (int corner = 0; corner < 3; corner++)
		{
			indices.push_back(static_cast<uint32_t>(positions.size()));
			positions.push_back(middle + point());
		}
	}
	const TriangleTree tree(positions, indices);
	int hits = 0;
	for (int i = 0; i < 2000; i++)
	{
		const Ray ray{point() * 15.0f, point()};
		const HitSides sides = std::array{HitSides::Both, HitSides::Front, HitSides::Back}[size_t(i) % 3];
		std::optional<RayHit> wanted;
		for (uint32_t t = 0; t < indices.size() / 3; t++)
			if (const auto hit = HitTriangle(ray, positions[t * 3], positions[t * 3 + 1], positions[t * 3 + 2], sides);
				hit && (!wanted || hit->Distance < wanted->Distance))
				wanted = RayHit{t, hit->Distance, hit->IsFront};
		const std::optional<RayHit> found = tree.Hit(positions, indices, ray, sides);
		REQUIRE_EQ(found.has_value(), wanted.has_value());
		if (!found)
			continue;
		hits++;
		CHECK_EQ(found->Triangle, wanted->Triangle);
		CHECK_EQ(found->Distance, wanted->Distance);
		CHECK_EQ(found->IsFront, wanted->IsFront);
		CHECK_FALSE(tree.Hit(positions, indices, ray, sides, found->Distance * 0.99f));
	}
	CHECK_GT(hits, 200);
	CHECK_LT(hits, 1900);
}

TEST_CASE("A tree of nothing, and of what makes no sense, hits nothing")
{
	const Ray ray{{0, 0, 5}, {0, 0, -1}};
	CHECK_FALSE(TriangleTree().Hit({}, {}, ray, HitSides::Both));
	CHECK_FALSE(TriangleTree({}, {}).Hit({}, {}, ray, HitSides::Both));
	const float none = std::numeric_limits<float>::quiet_NaN();
	std::vector<vec3> positions(30, vec3(none));
	std::vector<uint32_t> indices(30);
	for (uint32_t i = 0; i < 30; i++)
		indices[i] = i;
	positions[0] = {-1, -1, 0}, positions[1] = {1, -1, 0}, positions[2] = {0, 1, 0};
	const std::optional<RayHit> hit = TriangleTree(positions, indices).Hit(positions, indices, ray, HitSides::Both);
	REQUIRE(hit); // The one that is good is still found.
	CHECK_EQ(hit->Triangle, 0);
}

TEST_SUITE_END();
