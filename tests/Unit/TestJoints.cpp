#include "Engine/Core/Log.h"
#include "Engine/Physics/JointShape.h"
#include "PhysicsFixture.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <limits>

using namespace Engine;

TEST_SUITE_BEGIN("Joints");

namespace
{

struct Joined : Physical
{
	Joint& Hold(Entity entity, Joint joint, Entity other = Entity::None)
	{
		if (other != Entity::None)
			joint.Other = Content.IdOf(other);
		Content.Add(entity, joint);
		return Of(entity);
	}
	Joint& Of(Entity entity) { return *Content.TryGet<Joint>(entity); }
	size_t CountWarnings(std::string_view words) const // Since the test began.
	{
		size_t count = 0;
		for (const LogEntry& entry : Log::ReadAfter(m_Before))
			count += entry.Message.find(words) != std::string::npos;
		return count;
	}
	// It hangs straight down from the world, with a ball of this weight as the last of it.
	std::vector<Entity> MakeChain(int count, float mass)
	{
		std::vector<Entity> links;
		for (int i = 0; i < count; i++)
		{
			const Entity link = MakeBody("Link", {0, -0.3f * static_cast<float>(i), 0},
				{.Shape = ColliderShape::Capsule, .Radius = 0.05f, .Height = 0.3f}, {.AngularDamping = 0.1f});
			Hold(link, {.Kind = JointKind::Ball, .Position = {0, 0.15f, 0}},
				links.empty() ? Entity::None : links.back());
			links.push_back(link);
		}
		const Entity weight =
			MakeBody("Weight", {0, -0.3f * static_cast<float>(count) - 0.1f, 0}, s_Ball, {.Mass = mass});
		Hold(weight, {.Kind = JointKind::Ball, .Position = {0, 0.25f, 0}}, links.back());
		links.push_back(weight);
		return links;
	}
	// Along all of it, from the middle of the first one to the middle of the last.
	float LengthOf(const std::vector<Entity>& links) const
	{
		float length = 0;
		for (size_t i = 1; i < links.size(); i++)
			length += glm::distance(At(links[i - 1]), At(links[i]));
		return length;
	}
	// A row of planks from one shore to the other, each held to the one before it. It hangs through a little: one that
	// is built taut pulls at its ends many times harder than it weighs.
	std::vector<Entity> MakeBridge(int count, float breakForce)
	{
		const auto lengths = static_cast<float>(count);
		const Entity left = Make("Left", {-0.5f, 0, 0}, {.Size = {1, 0.2f, 2}});
		const Entity right = Make("Right", {lengths + 0.5f, 0, 0}, {.Size = {1, 0.2f, 2}});
		const auto endOf = [&](int i)
		{
			const float away = 2 * static_cast<float>(i) / lengths - 1;
			return vec3(i, 0.6f * (away * away - 1), 0);
		};
		std::vector<Entity> planks;
		for (int i = 0; i < count; i++)
		{
			const vec3 from = endOf(i), way = endOf(i + 1) - from;
			const Entity plank = MakeBody("Plank", from + way * 0.5f, {.Size = {0.94f, 0.1f, 2}, .Friction = 1},
				{.Mass = 5, .AngularDamping = 1});
			Content.TryGet<Transform>(plank)->Rotation = glm::angleAxis(std::atan2(way.y, way.x), vec3(0, 0, 1));
			const float half = glm::length(way) / 2;
			Hold(plank, {.Position = {-half, 0, 0}, .Axis = {0, 0, 1}, .BreakForce = breakForce},
				i == 0 ? left : planks.back());
			planks.push_back(plank);
		}
		// A body has one joint on it. The second one of the last plank is on an entity below it.
		const Entity end = Content.Create("End", planks.back());
		Content.Add(end, Transform{vec3(glm::length(endOf(count) - endOf(count - 1)) / 2, 0, 0)});
		Hold(end, {.Axis = {0, 0, 1}, .BreakForce = breakForce}, right);
		return planks;
	}

private:
	uint64_t m_Before = Log::LastNumber();
};

const Body s_Floating{.GravityScale = 0, .Damping = 0, .AngularDamping = 0};

} // namespace

TEST_CASE_FIXTURE(Joined, "A door swings to its limit and stays there")
{
	const Entity frame = Make("Frame", {-0.6f, 1, 0}, {.Size = {0.2f, 2, 0.2f}});
	// It is hung up at its left edge.
	const Entity door = MakeBody("Door", {0, 1, 0}, {.Size = {1, 2, 0.05f}}, {.Mass = 20});
	Hold(door, {.Position = {-0.5f, 0, 0}, .HasLimits = true, .Least = -100, .Most = 0}, frame);
	Step(60);
	CHECK_LT(glm::distance(At(door), vec3(0, 1, 0)), 0.002f); // Nothing moves it, and it does not sink.
	CHECK_LT(std::abs(Of(door).Travel), 0.1f);
	CHECK_EQ(Of(door).Force, doctest::Approx(20 * 9.81).epsilon(0.05)); // The hinge carries it.

	BodyOf(door).PushAt({0, 0, 40}, At(door) + vec3(0.5f, 0, 0));
	float widest = 0;
	for (int i = 0; i < 600; i++)
	{
		Step();
		widest = std::min(widest, Of(door).Travel);
		// Its edge stays at the frame.
		const vec3 edge(WorldMatrix(Content, door) * vec4(-0.5f, 0, 0, 1));
		CHECK_LT(glm::distance(edge, vec3(-0.5f, 1, 0)), 0.02f);
	}
	CHECK_LT(widest, -97);
	CHECK_GT(widest, -103);
	// It does not spring back from there, and gravity does not move it.
	CHECK_EQ(Of(door).Travel, doctest::Approx(-100).epsilon(0.03));
	CHECK(BodyOf(door).IsAsleep);

	BodyOf(door).PushAt({60, 0, 0}, At(door)); // Slammed: its other limit is where it began.
	widest = -100;
	for (int i = 0; i < 300; i++)
	{
		Step();
		widest = std::max(widest, Of(door).Travel);
	}
	CHECK_LT(widest, 5);
	CHECK_LT(std::abs(Of(door).Travel), 0.5f);
}

TEST_CASE_FIXTURE(Joined, "A chain hangs still")
{
	std::vector<Entity> links;
	for (int i = 0; i < 12; i++)
	{
		const Entity link =
			MakeBody("Link", {0, 10 - 0.3f * i, 0}, {.Shape = ColliderShape::Capsule, .Radius = 0.05f, .Height = 0.3f},
				{.Damping = 0.2f, .AngularDamping = 0.5f});
		Hold(link, {.Kind = JointKind::Ball, .Position = {0, 0.15f, 0}}, links.empty() ? Entity::None : links.back());
		links.push_back(link);
	}
	const Entity weight = MakeBody("Weight", {0, 10 - 0.3f * 12 - 0.1f, 0}, s_Ball, {.Mass = 5});
	Hold(weight, {.Kind = JointKind::Fixed, .Position = {0, 0.25f, 0}}, links.back());
	Step(120);
	std::vector<vec3> before;
	for (const Entity link : links)
		before.push_back(At(link));
	Step(300);
	for (size_t i = 0; i < links.size(); i++)
	{
		CHECK_LT(glm::distance(At(links[i]), before[i]), 1e-3f);
		CHECK_LT(glm::distance(At(links[i]), vec3(0, 10 - 0.3f * i, 0)), 0.02f);
	}
	CHECK(BodyOf(weight).IsAsleep);
	CHECK_EQ(Of(links[0]).Force, doctest::Approx(17 * 9.81).epsilon(0.05)); // All that hangs from it.
	CHECK_EQ(Of(links[11]).Force, doctest::Approx(6 * 9.81).epsilon(0.05));

	// Pushed, it swings, holds together and comes to rest again.
	BodyOf(weight).Push({20, 0, 0});
	float farthest = 0, longest = 0;
	for (int i = 0; i < 1200; i++)
	{
		Step();
		farthest = std::max(farthest, At(weight).x);
		longest = std::max(longest, glm::distance(At(links[0]), At(weight)));
	}
	CHECK_GT(farthest, 1);
	CHECK_LT(longest, 3.7f * 1.01f); // docs/PHYSICS.md says how much a chain stretches.
	CHECK_LT(std::abs(At(weight).x), 0.3f);
}

// Jolt alone would wake a chain link by link, and what is awake below the ones that sleep falls meanwhile.
TEST_CASE_FIXTURE(Joined, "What hangs together wakes together")
{
	std::vector<Entity> links = MakeChain(30, 5);
	Step(180);
	for (const Entity link : links)
		REQUIRE(BodyOf(link).IsAsleep);
	float most = 0; // How much longer it may get: docs/PHYSICS.md.
	SUBCASE("when it is pushed")
	{
		most = 0.015f;
		BodyOf(links.back()).Push({20, 0, 0});
	}
	SUBCASE("when something hits it")
	{
		most = 0.03f;
		MakeBody("Ball", {1, 0.3f * -15, 0}, {.Shape = ColliderShape::Sphere, .Radius = 0.1f},
			{.Mass = 2, .GravityScale = 0, .Velocity = {-5, 0, 0}});
		int steps = 0;
		while (BodyOf(links[15]).IsAsleep && steps++ < 60)
			Step();
		REQUIRE_LT(steps, 60);
	}
	Step();
	for (const Entity link : links)
		CHECK_FALSE(BodyOf(link).IsAsleep);
	float longest = 0;
	for (int i = 0; i < 300; i++)
	{
		longest = std::max(longest, LengthOf(links));
		Step();
	}
	CHECK_LT(longest, 9.1f * (1 + most));
	// What only hangs from the same place sleeps on.
	const Entity lamp = MakeBody("Lamp", {5, 0, 0}, s_Ball), other = MakeBody("Other", {10, 0, 0}, s_Ball);
	const Entity beam = Make("Beam", {7, 2, 0}, {.Size = {8, 0.2f, 0.2f}});
	Hold(lamp, {.Kind = JointKind::Ball, .Position = {0, 2, 0}}, beam);
	Hold(other, {.Kind = JointKind::Ball, .Position = {0, 2, 0}}, beam);
	Step(180);
	REQUIRE(BodyOf(lamp).IsAsleep);
	REQUIRE(BodyOf(other).IsAsleep);
	BodyOf(lamp).Push({1, 0, 0});
	Step(5);
	CHECK_FALSE(BodyOf(lamp).IsAsleep);
	CHECK(BodyOf(other).IsAsleep);
	// Two that no longer move by themselves are held by nothing, until one of them does again.
	BodyOf(lamp).Kind = BodyKind::Kinematic;
	Step(5);
	BodyOf(lamp).Kind = BodyKind::Dynamic;
	Step(120);
	CHECK_EQ(glm::distance(At(lamp), vec3(5, 2, 0)), doctest::Approx(2).epsilon(0.01));
}

// Light links can hold what is heavy only roughly. A rope beside them, from the weight to where all of it hangs, does
// it for them.
TEST_CASE_FIXTURE(Joined, "A chain that is let go from level stays whole, also one of small balls with long arms")
{
	Collider link{.Shape = ColliderShape::Sphere, .Radius = 0.05f}; // It weighs next to nothing to turn.
	SUBCASE("small balls") {}
	SUBCASE("rods")
	{
		link = {.Size = {0.3f, 0.1f, 0.1f}};
	}
	std::vector<Entity> links;
	for (int i = 0; i < 30; i++)
	{
		const Entity one = MakeBody("Link", {0.3f * i, 0, 0}, link);
		Hold(one, {.Kind = JointKind::Ball, .Position = {-0.15f, 0, 0}}, links.empty() ? Entity::None : links.back());
		links.push_back(one);
	}
	float longest = 0;
	for (int i = 0; i < 600; i++)
	{
		Step();
		longest = std::max(longest, LengthOf(links));
	}
	CHECK_LT(longest, 8.7f * 1.07f);                       // docs/PHYSICS.md says how much a chain stretches.
	CHECK_LT(glm::distance(At(links[0]), vec3(0)), 0.35f); // Its hook is 0.15 m from there.
	CHECK_LT(LengthOf(links), 8.7f * 1.05f);
}

TEST_CASE_FIXTURE(Joined, "What one joint holds swings as heavy as it is, also after it held something else")
{
	const Collider small{.Shape = ColliderShape::Sphere, .Radius = 0.1f};
	const Body still{.GravityScale = 0, .Damping = 0, .AngularDamping = 0};
	const Entity lamp = MakeBody("Lamp", {2, 0, 0}, small, still);
	Hold(lamp, {.Kind = JointKind::Hinge, .Position = {-2, 0, 0}, .Axis = {0, 0, 1}});
	const Entity other = MakeBody("Other", {2, 0, 5}, small, still);
	Hold(other, {.Kind = JointKind::Hinge, .Position = {-2, 0, 0}, .Axis = {0, 0, 1}});
	const Entity below = MakeBody("Below", {6, 0, 5}, small, still);
	Hold(below, {.Kind = JointKind::Ball, .Position = {-2, 0, 0}}, other);
	Step(2);
	Content.Destroy(below);
	Step();
	BodyOf(lamp).GravityScale = BodyOf(other).GravityScale = 1;
	float fastest = 0;
	for (int i = 0; i < 80; i++)
	{
		Step();
		CHECK_LT(glm::distance(At(lamp) + vec3(0, 0, 5), At(other)), 1e-4f);
		fastest = std::max(fastest, glm::length(BodyOf(lamp).Velocity));
	}
	// What it falls by turns into going and turning: v² (1 + 2/5 r² / l²) = 2 g l.
	CHECK_EQ(fastest, doctest::Approx(std::sqrt(2 * 9.81 * 2 / (1 + 0.4 / 400))).epsilon(0.03));
}

TEST_CASE_FIXTURE(Joined, "A chain with a rope beside it holds a heavy weight")
{
	std::vector<Entity> links = MakeChain(30, 50);
	const Entity rope = Content.Create("Rope", links.back());
	Content.Add(rope, Transform{});
	Hold(rope,
		{.Kind = JointKind::Distance, .Position = {0, 0.25f, 0}, .OtherPosition = {0, 0.15f, 0}, .HasLimits = true});
	Step(180);
	CHECK_EQ(LengthOf(links), doctest::Approx(9.1f).epsilon(0.001));
	BodyOf(links.back()).Push({200, 0, 0});
	float longest = 0, farthest = 0;
	for (int i = 0; i < 400; i++)
	{
		Step();
		longest = std::max(longest, glm::distance(At(links.back()), vec3(0, 0.15f, 0)));
		farthest = std::max(farthest, At(links.back()).x);
	}
	CHECK_GT(farthest, 2);
	CHECK_LT(longest, 9.25f + 0.01f);
}

TEST_CASE_FIXTURE(Joined, "A bridge carries what it can and breaks under too much weight")
{
	const std::vector<Entity> planks = MakeBridge(8, 3000);
	const float before = At(planks[4]).y;
	Step(240);
	CHECK_EQ(At(planks[4]).y, doctest::Approx(before).epsilon(0.05)); // It hangs as it was built.
	// It takes some seconds until all of its weight hangs at the ends, and it would fall asleep before.
	for (int i = 0; i < 480; i++)
	{
		BodyOf(planks[4]).Push({0, i % 2 ? 0.001f : -0.001f, 0});
		Step();
	}
	// They pull by its weight and length over eight times how far it hangs through, and hold half of the weight.
	CHECK_EQ(Of(planks[0]).Force, doctest::Approx(40 * 9.81 * std::hypot(8 / (8 * 0.6), 0.5)).epsilon(0.02));
	const Entity crate = MakeBody("Crate", {4, -0.1f, 0}, {.Size = vec3(0.8f), .Friction = 1}, {.Mass = 20});
	size_t broken = 0;
	for (int i = 0; i < 240; i++)
	{
		Step();
		broken += Get().Breaks().size();
	}
	CHECK_EQ(broken, 0);
	CHECK_GT(At(crate).y, -0.6f);
	CHECK_LT(At(crate).y, 0.1f);

	const Entity anvil = MakeBody("Anvil", {4.5f, 1, 0}, {.Size = vec3(0.8f)}, {.Mass = 800});
	std::vector<JointBreak> breaks;
	for (int i = 0; i < 180; i++)
	{
		Step();
		breaks.insert(breaks.end(), Get().Breaks().begin(), Get().Breaks().end());
	}
	REQUIRE_FALSE(breaks.empty());
	CHECK_GT(breaks[0].Force, 3000);
	CHECK(Of(breaks[0].Joint).IsBroken);
	CHECK_GT(breaks[0].Position.x, -0.6f);
	CHECK_LT(breaks[0].Position.x, 8);
	CHECK_LT(At(anvil).y, -5);
	CHECK(Get().Breaks().empty()); // Only in the step in which it happens.
}

TEST_CASE_FIXTURE(Joined, "A lift goes where its motor takes it, holds what is on it and stops when it is told to")
{
	const Entity cabin = MakeBody("Cabin", {0, 0, 0}, {.Size = {2, 0.2f, 2}}, {.Mass = 100});
	Joint& lift = Hold(cabin, {.Kind = JointKind::Slider,
								  .HasLimits = true,
								  .Least = 0,
								  .Most = 6,
								  .Motor = JointMotor::Target,
								  .Speed = 2,
								  .Target = 5,
								  .Strength = 5000});
	const Entity box = MakeBody("Box", {0, 0.6f, 0}, s_Box, {.Mass = 50});
	Step(60);
	CHECK_EQ(At(cabin).y, doctest::Approx(2).epsilon(0.05));
	CHECK_EQ(Of(cabin).Travel, doctest::Approx(At(cabin).y).epsilon(0.001));
	CHECK_EQ(BodyOf(cabin).Velocity.y, doctest::Approx(2).epsilon(0.02));
	Step(180);
	CHECK_EQ(At(cabin).y, doctest::Approx(5).epsilon(0.002));
	CHECK_EQ(At(box).y, doctest::Approx(5.6).epsilon(0.005));
	Step(120);
	CHECK(BodyOf(cabin).IsAsleep);
	CHECK_EQ(Of(cabin).Force, doctest::Approx(150 * 9.81).epsilon(0.05));

	Of(cabin).Target = 0; // It wakes up and goes back, too slowly for something that nobody wants to move.
	Of(cabin).Speed = 0.01f;
	Step(300);
	CHECK_EQ(At(cabin).y, doctest::Approx(4.95).epsilon(0.001));
	Of(cabin).Motor = JointMotor::Speed; // With 0 it is a brake.
	Of(cabin).Speed = 0;
	Step(120);
	CHECK_EQ(At(cabin).y, doctest::Approx(4.95).epsilon(0.001));
	Of(cabin).Strength = 1000; // Too weak for the two of them: they go down.
	Step(60);
	CHECK_LT(At(cabin).y, 4);
	Of(cabin).Motor = JointMotor::Off;
	Step(120);
	CHECK_EQ(At(cabin).y, doctest::Approx(0).epsilon(0.02)); // Its limit.
	CHECK_EQ(&lift, &Of(cabin));
}

TEST_CASE_FIXTURE(Joined, "A car drives on four wheels, steers and brakes")
{
	Make("Ground", {0, -0.5f, 0}, {.Size = {400, 1, 400}, .Friction = 1});
	// Between its wheels, because only the hubs are held to it: a wheel and the car would bump into each other.
	const Entity car = MakeBody("Car", {0, 0.8f, 0}, {.Size = {1, 0.5f, 3.6f}}, {.Mass = 800});
	std::vector<Entity> wheels, hubs;
	for (int i = 0; i < 4; i++)
	{
		const vec3 place(i % 2 ? 0.95f : -0.95f, 0.4f, i < 2 ? -1.2f : 1.2f);
		// A wheel is on a hub, which steers and is sprung.
		const Entity hub = Content.Create("Hub");
		Content.Add(hub, Transform{place});
		Content.Add(hub, Body{.Mass = 20});
		Hold(hub,
			{.Kind = i < 2 ? JointKind::Hinge : JointKind::Fixed,
				.HasLimits = true,
				.Least = -35,
				.Most = 35,
				.Motor = JointMotor::Target,
				.Strength = 5000},
			car);
		const Entity wheel =
			MakeBody("Wheel", place, {.Shape = ColliderShape::Sphere, .Radius = 0.4f, .Friction = 1.5f}, {.Mass = 20});
		Hold(wheel, {.Kind = JointKind::Hinge, .Axis = {1, 0, 0}, .Motor = JointMotor::Speed, .Strength = 300}, hub);
		wheels.push_back(wheel);
		hubs.push_back(hub);
	}
	Step(60);
	CHECK_EQ(At(car).y, doctest::Approx(0.8).epsilon(0.02));
	CHECK_LT(glm::length(vec2(At(car).x, At(car).z)), 0.02f); // The brakes are on.
	for (const Entity wheel : wheels)
		Of(wheel).Speed = -720; // Forward is -Z.
	Step(180);
	CHECK_LT(At(car).z, -6);
	CHECK_LT(std::abs(At(car).x), 0.3f);
	const float speed = glm::length(BodyOf(car).Velocity);
	CHECK_GT(speed, 4);
	CHECK_LT(speed, 0.4f * glm::radians(720.0f) + 0.2f);
	for (int i = 0; i < 2; i++)
		Of(hubs[i]).Target = 25; // To the left.
	Step(120);
	CHECK_LT(At(car).x, -1);
	CHECK_GT(FromMatrix(WorldMatrix(Content, car)).Rotation.y, 0.1f);
	for (const Entity wheel : wheels)
		Of(wheel).Speed = 0;
	Step(180);
	CHECK_LT(glm::length(BodyOf(car).Velocity), 0.05f);
	CHECK_EQ(At(car).y, doctest::Approx(0.8).epsilon(0.05));
}

TEST_CASE_FIXTURE(Joined, "A rope is loose until it is taut, a rod is always as long, and a spring swings")
{
	const Entity roped = MakeBody("Roped", {0, 9, 0}, s_Ball);
	Hold(roped, {.Kind = JointKind::Distance, .OtherPosition = {0, 10, 0}, .HasLimits = true, .Most = 4});
	const Entity rod = MakeBody("Rod", {13, 10, 0}, s_Ball, {.Damping = 0});
	Hold(rod, {.Kind = JointKind::Distance, .OtherPosition = {10, 10, 0}});
	// Without a length it is as long as it is at first.
	const Entity slack = MakeBody("Slack", {20, 8, 0}, s_Ball);
	Hold(slack, {.Kind = JointKind::Distance, .OtherPosition = {20, 10, 0}, .HasLimits = true});
	const Entity sprung = MakeBody("Sprung", {30, 8, 0}, s_Ball, {.Damping = 0});
	Hold(sprung, {.Kind = JointKind::Distance, .OtherPosition = {30, 10, 0}, .Frequency = 1, .Damping = 0});
	Step(20);
	CHECK_EQ(At(roped).y, doctest::Approx(9 - 9.81 / 2 / 9).epsilon(0.01)); // It falls freely.
	CHECK_EQ(Of(roped).Force, 0);
	float shortest = 100, longest = 0, lowest = 100, highest = 0;
	for (int i = 0; i < 400; i++)
	{
		Step();
		const float length = glm::distance(At(rod), vec3(10, 10, 0));
		shortest = std::min(shortest, length);
		longest = std::max(longest, length);
		lowest = std::min(lowest, At(sprung).y);
		highest = std::max(highest, At(sprung).y);
	}
	CHECK_EQ(At(roped).y, doctest::Approx(6).epsilon(0.005));
	CHECK_EQ(Of(roped).Travel, doctest::Approx(4).epsilon(0.005));
	CHECK_EQ(At(slack).y, doctest::Approx(8).epsilon(0.005));
	CHECK_GT(shortest, 2.98f);
	CHECK_LT(longest, 3.02f);
	// 1 Hz gives way by g / (2π)² = 0.25 m, and swings by as much again.
	CHECK_EQ(lowest, doctest::Approx(7.5).epsilon(0.02));
	CHECK_EQ(highest, doctest::Approx(8).epsilon(0.02));
}

TEST_CASE_FIXTURE(Joined, "What is fixed is as one, a ball turns within its cone, and soft limits give way")
{
	const Entity post = Make("Post", {0, 5, 0}, {.Size = vec3(0.2f)});
	const Entity arm = MakeBody("Arm", {1, 5, 0}, {.Size = {2, 0.2f, 0.2f}}, {.Mass = 2});
	Hold(arm, {.Kind = JointKind::Fixed, .Position = {-1, 0, 0}}, post);
	const Entity lamp = MakeBody("Lamp", {10, 4, 0}, {.Size = {0.2f, 2, 0.2f}});
	Hold(lamp, {.Kind = JointKind::Ball, .Position = {0, 1, 0}, .HasLimits = true, .Most = 30});
	const Entity free = MakeBody("Free", {20, 4, 0}, {.Size = {0.2f, 2, 0.2f}});
	Hold(free, {.Kind = JointKind::Ball, .Position = {0, 1, 0}});
	Step(60);
	CHECK_LT(glm::distance(At(arm), vec3(1, 5, 0)), 0.01f);
	CHECK_EQ(Of(arm).Force, doctest::Approx(2 * 9.81).epsilon(0.05));
	CHECK_EQ(Of(arm).Torque, doctest::Approx(2 * 9.81).epsilon(0.05)); // Its middle is 1 m away.
	BodyOf(lamp).Push({6, 0, 3});
	BodyOf(free).Push({6, 0, 3});
	float widest = 0, freest = 0;
	for (int i = 0; i < 300; i++)
	{
		Step();
		widest = std::max(widest, Of(lamp).Travel);
		freest = std::max(freest, glm::degrees(std::acos(std::clamp((5 - At(free).y) / 1.0f, -1.0f, 1.0f))));
	}
	CHECK_GT(widest, 28);
	CHECK_LT(widest, 34);
	CHECK_GT(freest, 60);

	const Entity flap = MakeBody("Flap", {30.5f, 5, 0}, {.Size = {1, 0.1f, 1}}, {.AngularDamping = 1});
	Hold(flap, {.Position = {-0.5f, 0, 0}, .Axis = {0, 0, 1}, .HasLimits = true, .Frequency = 1.5f, .Damping = 0.5f});
	Step(600);
	// Gravity bends it down until the spring holds it: by m g / 2 · cos a = (2π · 1.5)² · m / 3 · a.
	CHECK_EQ(Of(flap).Travel, doctest::Approx(-9.3).epsilon(0.05));
	CHECK_LT(glm::length(BodyOf(flap).AngularVelocity), 0.5f);
	const Entity stiff = MakeBody("Stiff", {40.5f, 5, 0}, {.Size = {1, 0.1f, 1}});
	Hold(stiff, {.Position = {-0.5f, 0, 0}, .Axis = {0, 0, 1}, .HasLimits = true}); // No room at all.
	Step(60);
	CHECK_LT(glm::distance(At(stiff), vec3(40.5f, 5, 0)), 0.01f);
}

TEST_CASE_FIXTURE(Joined, "In a flat scene joints hold in the plane")
{
	MakeFlat();
	const Entity hook = Make("Hook", {0, 10, -4}, {.Size = vec3(0.1f)});
	const Entity pendulum =
		MakeBody("Pendulum", {1, 10, 3}, {.Size = {2, 0.2f, 1}}, {.Damping = 0, .AngularDamping = 0});
	Hold(pendulum, {.Position = {-1, 0, 0}}, hook); // Its Axis is Y, which means nothing here.
	const Entity lift = MakeBody("Lift", {10, 0, 0}, s_Box);
	Hold(lift, {.Kind = JointKind::Slider, .Motor = JointMotor::Speed, .Speed = 1, .Strength = 100});
	const Entity beam = MakeBody("Beam", {21, 0, 0}, {.Size = {2, 0.2f, 1}});
	Hold(beam, {.Kind = JointKind::Fixed, .Position = {-1, 0, 0}});
	const Entity rope = MakeBody("Rope", {30, 9, 5}, s_Ball);
	Hold(rope, {.Kind = JointKind::Distance, .OtherPosition = {30, 10, -5}, .HasLimits = true, .Most = 3});
	const Entity arm = MakeBody("Arm", {40, 9, 0}, {.Size = {0.2f, 2, 1}});
	Hold(arm, {.Kind = JointKind::Ball, .Position = {0, 1, 0}, .HasLimits = true, .Most = 20});
	const Entity ball = MakeBody("Ball", {50, 9, 0}, {.Size = {0.2f, 2, 1}});
	Hold(ball, {.Kind = JointKind::Ball, .Position = {0, 1, 0}});
	Step();
	BodyOf(arm).Push({9, 0, 0});
	float lowest = 0, swung = 0;
	for (int i = 0; i < 120; i++)
	{
		Step();
		lowest = std::min(lowest, Of(pendulum).Travel);
		swung = std::max(swung, std::abs(Of(arm).Travel));
		CHECK_LT(std::abs(glm::distance(vec2(At(pendulum)), vec2(0, 10)) - 1), 0.02f);
	}
	CHECK_LT(lowest, -150); // Clockwise is below 0, seen from the front.
	CHECK_EQ(At(pendulum).z, 3);
	CHECK_EQ(At(lift).y, doctest::Approx(2).epsilon(0.02));
	CHECK_EQ(At(lift).x, doctest::Approx(10));
	CHECK_LT(glm::distance(At(beam), vec3(21, 0, 0)), 0.02f);
	CHECK_EQ(At(rope).y, doctest::Approx(7).epsilon(0.01));
	CHECK_EQ(At(rope).z, 5);
	CHECK_GT(swung, 18);
	CHECK_LT(swung, 25);
	CHECK_EQ(At(ball).y, doctest::Approx(9).epsilon(0.01));

	const Entity wrong = MakeBody("Wrong", {60, 0, 0}, s_Box);
	Hold(wrong, {.Kind = JointKind::Slider, .Axis = {0, 0, 1}});
	Step(30);
	CHECK_LT(At(wrong).y, -0.5f);
	CHECK_EQ(CountWarnings("Wrong: the Axis of its Joint has no length in the plane of X and Y"), 1);
}

TEST_CASE_FIXTURE(Joined, "What is joined passes through each other, unless it is asked not to")
{
	MakeFloor();
	const auto make = [&](float x, bool collides)
	{
		const Entity base = MakeBody("Base", {x, 0.5f, 0}, s_Box, {.Mass = 50});
		const Entity lid = MakeBody("Lid", {x, 1.21f, 0}, {.Size = {1, 0.4f, 1}});
		Hold(lid, {.Position = {-0.5f, 0, 0}, .Axis = {0, 0, 1}, .Collides = collides}, base);
		return lid;
	};
	const Entity through = make(0, false), against = make(5, true);
	float lowest = 0;
	for (int i = 0; i < 120; i++)
	{
		Step();
		lowest = std::min(lowest, Of(through).Travel);
	}
	CHECK_LT(lowest, -80); // It falls through its box, and hangs down there.
	CHECK_GT(Of(against).Travel, -10);
	CHECK_EQ(TouchesOf(through).find("Base"), std::string::npos);
	CHECK_NE(TouchesOf(against).find("Base"), std::string::npos);
	// Others are still in its way, and so is the box once the joint is gone.
	const Entity ball = MakeBody("Ball", {0, 4, 0}, s_Ball);
	Step(120);
	CHECK_GT(At(ball).y, 1);
	const vec3 box = At(Content.Find(Of(through).Other));
	Content.Remove<Joint>(through);
	Content.Destroy(ball);
	*Content.TryGet<Transform>(through) = {.Position = box + vec3(0, 3, 0)};
	BodyOf(through).Velocity = BodyOf(through).AngularVelocity = vec3(0);
	Step(120);
	CHECK_GT(At(through).y, 1.1f);
}

TEST_CASE_FIXTURE(Joined, "A joint can be cut, mended, moved and taken away while a game is played")
{
	const Entity lamp = MakeBody("Lamp", {0, 5, 0}, s_Box);
	Hold(lamp, {.Kind = JointKind::Slider, .HasLimits = true, .Least = -1, .Most = 1});
	Step(120);
	CHECK_EQ(At(lamp).y, doctest::Approx(4).epsilon(0.01));
	// Made anew, as it is heavier now, it still knows where it began.
	BodyOf(lamp).Mass = 3;
	Content.TryGet<Collider>(lamp)->Size = {1, 2, 1};
	Step(60);
	CHECK_EQ(At(lamp).y, doctest::Approx(4).epsilon(0.01));
	CHECK_EQ(Of(lamp).Travel, doctest::Approx(-1).epsilon(0.01));
	Of(lamp).Least = -2;
	Step(120);
	CHECK_EQ(At(lamp).y, doctest::Approx(3).epsilon(0.01));

	Of(lamp).IsBroken = true;
	Step(30);
	CHECK_LT(At(lamp).y, 2.5f);
	CHECK(Get().Breaks().empty()); // Whoever cut it knows.
	const float before = At(lamp).y;
	BodyOf(lamp).Velocity = vec3(0);
	Of(lamp).IsBroken = false; // From where it is now.
	Step(180);
	CHECK_EQ(At(lamp).y, doctest::Approx(before - 2).epsilon(0.02));
	Content.Remove<Joint>(lamp);
	Step(60);
	CHECK_LT(At(lamp).y, before - 4);

	// What it hung from is shot away.
	const Entity hook = Make("Hook", {10, 8, 0}, {.Size = vec3(0.1f)});
	const Entity hung = MakeBody("Hung", {10, 7, 0}, s_Ball);
	Hold(hung, {.Kind = JointKind::Ball, .Position = {0, 1, 0}}, hook);
	Step(60);
	CHECK_EQ(At(hung).y, doctest::Approx(7).epsilon(0.002));
	Content.Destroy(hook);
	Step(30);
	CHECK_LT(At(hung).y, 6.5f);
	CHECK(Of(hung).IsBroken);
	CHECK_EQ(CountWarnings("Hung"), 0);

	// It is held by one that is moved about.
	const Entity crane =
		MakeBody("Crane", {20, 8, 0}, {.Size = vec3(0.1f)}, {.Kind = BodyKind::Kinematic, .Velocity = {1, 0, 0}});
	const Entity load = MakeBody("Load", {20, 6, 0}, s_Ball, {.Damping = 0.5f});
	Hold(load, {.Kind = JointKind::Distance, .OtherPosition = vec3(0)}, crane);
	Step(300);
	CHECK_EQ(At(load).x, doctest::Approx(25).epsilon(0.03));
	CHECK_EQ(glm::distance(At(load), At(crane)), doctest::Approx(2).epsilon(0.01));
}

TEST_CASE_FIXTURE(Joined, "Joints that hold nothing say why, and what would be right")
{
	const Entity floor = MakeFloor();
	const auto told = [&](std::string_view name, const Joint& joint, Entity other, bool hasBody, std::string_view what)
	{
		const Entity entity = Make(std::string(name), {0, 20, 0}, s_Box);
		if (hasBody)
			Content.Add(entity, Body());
		Hold(entity, joint, other);
		Step(2);
		CAPTURE(name);
		CHECK_EQ(CountWarnings(std::format("{}: {}", name, what)), 1);
		Content.Destroy(entity);
	};
	const Entity empty = Content.Create("Empty");
	const Entity figure = MakeFigure({5, 2, 5});
	const Entity still = MakeBody("Still", {0, 40, 0}, s_Box, {.Kind = BodyKind::Static});
	told("A", {}, floor, false, "its Joint holds nothing, because neither it nor anything above it has a Body");
	told("B", {}, empty, true, "its Joint cannot hold \"Empty\", which has neither a Body nor a Collider");
	told("C", {}, figure, true, "its Joint cannot hold \"Figure\", because a Character goes where it is steered");
	told("D", {.Other = {0x77}}, Entity::None, true, "its Joint holds nothing, because its Other is not there");
	Hold(still, {}, floor);
	Step(2);
	CHECK_EQ(CountWarnings("Still: its Joint does nothing, because none of those it holds has a Dynamic Body"), 1);
	const Entity own = MakeBody("Own", {0, 60, 0}, s_Box);
	Hold(own, {}, Make("Part", {0, 1, 0}, s_Box, own));
	Step(2);
	CHECK_EQ(CountWarnings("Own: its Joint would hold \"Own\" to itself"), 1);
	BodyOf(still).Kind = BodyKind::Dynamic; // It holds as soon as it can.
	Step(60);
	CHECK_EQ(At(still).y, doctest::Approx(40).epsilon(0.001));

	const auto refused = [](const Joint& joint)
	{
		const Result<void> good = CheckJoint(joint);
		return good ? std::string("nothing") : good.GetError().Message;
	};
	CHECK_EQ(refused({}), "nothing");
	CHECK_EQ(refused({.HasLimits = true, .Least = 10, .Most = 40}),
		"Least has to be 0 or below and Most 0 or above, because 0 is how the two stand when the game begins");
	CHECK_EQ(refused({.Kind = JointKind::Distance, .HasLimits = true, .Least = 3, .Most = 2}),
		"the Least distance is above the Most");
	CHECK_EQ(refused({.Kind = JointKind::Distance, .HasLimits = true, .Least = 3}), "nothing");
	CHECK_EQ(refused({.Axis = vec3(0)}), "the Axis has no length");
	CHECK_EQ(refused({.Kind = JointKind::Distance, .Axis = vec3(0)}), "nothing");

	// What a game calculates wrong does no harm.
	const Entity good = MakeBody("Good", {0, 80, 0}, s_Box);
	Hold(good, {.Motor = JointMotor::Speed, .Speed = 10});
	Step(2);
	Of(good).Speed = std::numeric_limits<float>::quiet_NaN();
	Step(2);
	CHECK_EQ(Of(good).Speed, 10);
	Of(good).Position.x = std::numeric_limits<float>::infinity();
	Step(2);
	CHECK_EQ(Of(good).Position.x, 0);
	CHECK_EQ(At(good).y, doctest::Approx(80).epsilon(0.001));
}

TEST_CASE_FIXTURE(Joined, "Parents, size and mirrors count for joints")
{
	const auto makeDoor = [&](const Transform& place)
	{
		const Entity house = Content.Create("House");
		Content.Add(house, place);
		const Entity door = Content.Create("Door", house);
		Content.Add(door, Transform{vec3(0.5f, 0, 0)});
		Content.Add(door, Collider{.Size = {1, 2, 0.1f}});
		Content.Add(door, s_Floating);
		const Entity hinge = Content.Create("Hinge", door);
		Content.Add(hinge, Transform{vec3(-0.5f, 0, 0)});
		Hold(hinge,
			{.HasLimits = true, .Least = 0, .Most = 90, .Motor = JointMotor::Speed, .Speed = 180, .Strength = 1000});
		return hinge;
	};
	const Entity plain = makeDoor({}), large = makeDoor({.Position = {20, 0, 0}, .Scale = vec3(3)}),
				 mirrored = makeDoor({.Position = {40, 0, 0}, .Scale = {-1, 1, 1}}),
				 turned =
					 makeDoor({.Position = {60, 0, 0}, .Rotation = glm::angleAxis(glm::radians(90.0f), vec3(0, 1, 0))});
	Step(120);
	const auto edgeOf = [&](Entity hinge)
	{ return vec3(WorldMatrix(Content, Content.ParentOf(hinge)) * vec4(0.5f, 0, 0, 1)); };
	// It opens towards -Z, the mirrored one as well.
	CHECK_LT(glm::distance(edgeOf(plain), vec3(0, 0, -1)), 0.03f);
	CHECK_LT(glm::distance(edgeOf(large), vec3(20, 0, -3)), 0.1f);
	CHECK_LT(glm::distance(edgeOf(mirrored), vec3(40, 0, -1)), 0.03f);
	CHECK_LT(glm::distance(edgeOf(turned), vec3(59, 0, 0)), 0.03f);
	for (const Entity hinge : {plain, large, mirrored, turned})
		CHECK_EQ(Of(hinge).Travel, doctest::Approx(90).epsilon(0.02));
}

TEST_CASE("Joints make the same game the same to the last bit")
{
	const auto play = []
	{
		Joined game;
		game.MakeFloor();
		std::vector<Entity> bodies = game.MakeBridge(8, 2500);
		for (const Entity plank : bodies)
			game.Content.TryGet<Transform>(plank)->Position.y += 3;
		for (int i = 0; i < 20; i++)
		{
			const Entity link = game.MakeBody("Link", {-6, 9 - 0.3f * i, 0.01f * i},
				{.Shape = ColliderShape::Capsule, .Radius = 0.05f, .Height = 0.3f});
			game.Hold(link, {.Kind = i % 3 ? JointKind::Ball : JointKind::Distance, .Position = {0, 0.15f, 0}},
				i % 5 ? bodies.back() : Entity::None);
			bodies.push_back(link);
		}
		std::vector<float> places;
		size_t broken = 0;
		for (int i = 0; i < 240; i++)
		{
			if (i % 30 == 10)
				bodies.push_back(game.MakeBody("Weight", {i * 0.03f, 6, 0}, s_Ball, {.Mass = 40.0f + i}));
			if (i == 100)
				game.Of(bodies[12]).IsBroken = true;
			if (i == 130)
				game.Content.Remove<Joint>(bodies[15]);
			game.Step();
			broken += game.Get().Breaks().size();
			for (const Entity body : bodies)
				places.insert(places.end(), {game.At(body).x, game.At(body).y, game.At(body).z});
			places.push_back(static_cast<float>(broken));
		}
		CHECK_GT(broken, 0);
		return places;
	};
	CHECK(play() == play());
}

// Measured by hand: TestStarter UnitTests --test-case="What * cost*" --no-skip
TEST_CASE("What joints cost" * doctest::skip())
{
	for (const bool isBall : {true, false})
	{
		Joined game;
		std::vector<Entity> links;
		for (int i = 0; i < 100; i++)
		{
			const Entity link = game.MakeBody("Link", {0.3f * i, 0, 0}, {.Size = {0.3f, 0.1f, 0.1f}});
			game.Hold(link,
				{.Kind = isBall ? JointKind::Ball : JointKind::Hinge, .Position = {-0.15f, 0, 0}, .Axis = {0, 0, 1}},
				links.empty() ? Entity::None : links.back());
			links.push_back(link);
		}
		game.Get();
		Measure(
			isBall ? "A chain of 100 links that swings, a step" : "The same with hinges", 600, [&] { game.Step(); });
		MESSAGE("it is ", game.LengthOf(links), " m long, of 29.7");
	}
	{
		Joined game;
		for (int i = 0; i < 100; i++)
			game.Hold(game.MakeBody("Door", {2 * i, 0, 0}, {.Size = {1, 2, 0.1f}}, s_Floating),
				{.Position = {-0.5f, 0, 0}, .Motor = JointMotor::Speed, .Speed = 90});
		game.Get();
		Measure("100 doors that turn, a step", 600, [&] { game.Step(); });
	}
}

TEST_SUITE_END();
