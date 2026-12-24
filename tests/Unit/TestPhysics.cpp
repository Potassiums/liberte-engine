#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Core/Image.h"
#include "Engine/Core/Log.h"
#include "Engine/Game/EngineTypes.h"
#include "Engine/Game/Project.h"
#include "Engine/Math/Outline.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Physics/SolidTiles.h"
#include "Engine/Reflect/Value.h"
#include "Engine/Render/SpriteComponents.h"
#include "Engine/Render/SpriteShape.h"
#include "Engine/World/Transform.h"
#include "Engine/World/World.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

#include <array>
#include <chrono>
#include <cmath>
#include <functional>
#include <limits>
#include <random>

using namespace Engine;

TEST_SUITE_BEGIN("Physics");

namespace
{

struct Physical
{
	Physical()
		: Content(Registry)
	{
	}
	Entity Make(const std::string& name, const vec3& at, const Collider& collider, Entity parent = Entity::None)
	{
		const Entity entity = Content.Create(name, parent);
		Content.Add(entity, Transform{at});
		Content.Add(entity, collider);
		return entity;
	}
	Entity MakeBody(const std::string& name, const vec3& at, const Collider& collider, const Body& body = {})
	{
		const Entity entity = Make(name, at, collider);
		Content.Add(entity, body);
		return entity;
	}
	Entity MakeFigure(const vec3& at, const Character& character = {},
		const Collider& collider = {.Shape = ColliderShape::Capsule, .Radius = 0.3f, .Height = 1.6f})
	{
		const Entity entity = Make("Figure", at, collider);
		Content.Add(entity, character);
		return entity;
	}
	// 40 m wide, with its upper side at 0.
	Entity MakeFloor() { return Make("Floor", vec3(0, -0.5f, 0), {.Size = {40, 1, 40}}); }
	void MakeFlat(vec3 gravity = {0, -10, 0})
	{
		Content.Add(Content.Create("Physics"), PhysicsRules{.Gravity = gravity, .IsFlat = true});
	}
	Entity MakeTiles(const std::vector<std::string>& rows, vec2 at = vec2(0)) // The last row is the lowest.
	{
		TileMap map;
		for (size_t y = 0; y < rows.size(); y++)
			for (size_t x = 0; x < rows[y].size(); x++)
				if (rows[y][x] != ' ')
					map.Put({static_cast<int>(x), static_cast<int>(rows.size() - 1 - y)}, rows[y][x] - '0');
		const Entity entity = Make("Tiles", vec3(at, 0), {.Shape = ColliderShape::Tiles});
		Content.Add(entity, std::move(map));
		return entity;
	}

	PhysicsWorld& Get()
	{
		if (!Physics)
			Physics = std::make_unique<PhysicsWorld>(Content, Assets, Layers);
		return *Physics;
	}
	void Step(int count = 1)
	{
		for (int i = 0; i < count; i++)
			Get().Step(1.0f / 60);
	}
	void Walk(Entity figure, float speed, int count)
	{
		for (int i = 0; i < count; i++)
		{
			Content.TryGet<Character>(figure)->Velocity.x = speed;
			Step();
		}
	}
	vec3 At(Entity entity) const { return Content.TryGet<Transform>(entity)->Position; }
	Body& BodyOf(Entity entity) { return *Content.TryGet<Body>(entity); }
	Character& Of(Entity entity) { return *Content.TryGet<Character>(entity); }
	// "Begins Coin (trigger); "
	std::string TouchesOf(Entity entity)
	{
		std::string out;
		Get().EachTouch(entity,
			[&](const Touch& touch)
			{
				const char* phases[] = {"Begins", "Stays", "Ends"};
				out += std::format("{} {}{}; ", phases[static_cast<int>(touch.Phase)],
					Content.IsAlive(touch.Other) ? Content.NameOf(touch.Other) : "nothing",
					touch.IsTrigger ? " (trigger)" : "");
			});
		return out;
	}

	struct Types : ComponentRegistry
	{
		Types() { AddEngineComponents(*this); }
	} Registry;
	AssetDatabase Assets;
	std::vector<CollisionLayer> Layers;
	World Content;
	std::unique_ptr<PhysicsWorld> Physics; // After the world: it goes first.
};

const Collider s_Ball{.Shape = ColliderShape::Sphere};
const Collider s_Box;

} // namespace

TEST_CASE_FIXTURE(Physical, "What falls falls as on the earth, and comes to rest on the ground")
{
	MakeFloor();
	const Entity free = MakeBody("Free", {100, 50, 0}, s_Ball, {.Damping = 0});
	const Entity floating = MakeBody("Floating", {5, 5, 0}, s_Ball, {.GravityScale = 0});
	const Entity box = MakeBody("Box", {0, 3, 0}, s_Box);
	const Entity ball = MakeBody("Ball", {3, 3, 0}, s_Ball);
	const Entity capsule = MakeBody("Capsule", {-3, 3, 0}, {.Shape = ColliderShape::Capsule}, {.CanTurn = false});
	const Entity roof = MakeBody(
		"Roof", {-6, 3, 0}, {.Shape = ColliderShape::Polygon, .Size = vec3(2), .Points = {{-1, 0}, {1, 0}, {0, 1}}});
	Step(60);
	CHECK_EQ(At(free).y, doctest::Approx(50 - 9.81 / 2).epsilon(0.002));
	CHECK_EQ(BodyOf(free).Velocity.y, doctest::Approx(-9.81).epsilon(0.001));
	CHECK_EQ(At(floating), vec3(5, 5, 0));
	Step(180);
	CHECK_EQ(At(box).y, doctest::Approx(0.5).epsilon(0.05));
	CHECK_EQ(At(ball).y, doctest::Approx(0.5).epsilon(0.05));
	CHECK_EQ(At(capsule).y, doctest::Approx(1).epsilon(0.03));
	CHECK_LT(std::abs(At(roof).y), 0.03f);
	for (const Entity entity : {box, ball, capsule, roof})
	{
		CHECK(BodyOf(entity).IsAsleep);
		CHECK_EQ(BodyOf(entity).Velocity, vec3(0));
	}
	CHECK_EQ(Get().Counts().Awake, 1); // The one that has nothing below it.
}

TEST_CASE_FIXTURE(Physical, "Boxes stay on top of each other")
{
	for (const bool isFlat : {false, true})
	{
		if (isFlat)
			MakeFlat();
		MakeFloor();
		std::vector<Entity> boxes;
		for (int i = 0; i < 8; i++)
			boxes.push_back(MakeBody("Box", {isFlat ? 10 : 0, 0.5f + i, 0}, s_Box));
		Physics.reset();
		Step(300);
		for (int i = 0; i < 8; i++)
		{
			CHECK_LT(glm::distance(At(boxes[i]), vec3(isFlat ? 10 : 0, 0.5f + i, 0)), 0.1f);
			CHECK(BodyOf(boxes[i]).IsAsleep);
		}
	}
}

TEST_CASE_FIXTURE(
	Physical, "In a flat scene everything meets everything, wherever its Z is, and nothing leaves its plane")
{
	MakeFlat();
	Make("Floor", {0, -0.5f, -30}, {.Size = {200, 1, 0.01f}});
	const Entity box = MakeBody("Box", {0, 3, 7}, {.Size = {1, 1, 0.01f}}, {.AngularVelocity = {90, 90, 90}});
	const Entity ball = MakeBody("Ball", {0.3f, 6, -2}, s_Ball);
	Step(30);
	const Transform& turned = *Content.TryGet<Transform>(box);
	CHECK_GT(std::abs(turned.Rotation.z), 0.1f);
	CHECK_EQ(turned.Rotation.x, 0);
	CHECK_EQ(turned.Rotation.y, 0);
	Step(300);
	CHECK_EQ(At(box).z, 7);
	CHECK_EQ(At(ball).z, -2);
	CHECK_GT(At(box).y, 0.45f);
	CHECK_GT(At(ball).y, 0.45f);
}

TEST_CASE_FIXTURE(Physical, "A changed component has its effect in the next step")
{
	MakeFloor();
	const Entity ball = MakeBody("Ball", {0, 0.5f, 0}, s_Ball, {.Damping = 0});
	Step(120);
	REQUIRE(BodyOf(ball).IsAsleep);

	BodyOf(ball).Velocity = {0, 6, 0};
	Step();
	CHECK_FALSE(BodyOf(ball).IsAsleep);
	CHECK_EQ(BodyOf(ball).Velocity.y, doctest::Approx(6 - 9.81 / 60));
	Content.TryGet<Transform>(ball)->Position = {3, 8, 1};
	Step();
	CHECK_EQ(At(ball).x, 3);
	CHECK_GT(At(ball).y, 8);
	CHECK_EQ(At(ball).z, 1);

	BodyOf(ball).GravityScale = 0;
	BodyOf(ball).Velocity = vec3(0);
	BodyOf(ball).Push({4, 0, 0});
	Step();
	CHECK_EQ(BodyOf(ball).Velocity, vec3(4, 0, 0)); // It weighs 1 kg.
	BodyOf(ball).Force({0, 0, 60});
	Step();
	CHECK_EQ(BodyOf(ball).Velocity.z, doctest::Approx(1)); // 60 N for a sixtieth of a second.
	Step();
	CHECK_EQ(BodyOf(ball).Velocity.z, doctest::Approx(1)); // Only for one step.
	BodyOf(ball).PushAt({0, 1, 0}, At(ball) + vec3(0.5f, 0, 0));
	Step();
	CHECK_GT(BodyOf(ball).AngularVelocity.z, 100);

	// Heavier, larger, still.
	BodyOf(ball) = {.Mass = 10, .GravityScale = 0};
	BodyOf(ball).Push({10, 0, 0});
	Step(2);
	CHECK_EQ(BodyOf(ball).Velocity.x, 0); // It was made anew, and a push from before that is gone.
	BodyOf(ball).Push({10, 0, 0});
	Step();
	CHECK_EQ(BodyOf(ball).Velocity.x, doctest::Approx(1).epsilon(0.002));
	BodyOf(ball).Kind = BodyKind::Static;
	const vec3 before = At(ball);
	Step(10);
	CHECK_EQ(At(ball), before);
}

TEST_CASE_FIXTURE(Physical, "What something stood on is taken away, changed or moved, and it falls")
{
	std::vector<Entity> tables, balls;
	for (int i = 0; i < 4; i++)
	{
		tables.push_back(Make("Table", {i * 5, 0, 0}, {.Size = {2, 1, 2}}));
		balls.push_back(MakeBody("Box", {i * 5, 1, 0}, s_Box));
	}
	Step(120);
	for (const Entity ball : balls)
		REQUIRE(BodyOf(ball).IsAsleep);
	Content.Destroy(tables[0]);
	Content.Remove<Collider>(tables[1]);
	Content.TryGet<Collider>(tables[2])->Size = {2, 0.2f, 2};
	Content.TryGet<Transform>(tables[3])->Position = {0, 0, 50};
	Step();
	CHECK_EQ(TouchesOf(balls[0]), "Ends nothing; ");
	CHECK_EQ(TouchesOf(balls[1]), "Ends Table; ");
	Step(30);
	CHECK_LT(At(balls[0]).y, 0);
	CHECK_LT(At(balls[1]).y, 0);
	CHECK_EQ(At(balls[2]).y, doctest::Approx(0.6).epsilon(0.05));
	CHECK_LT(At(balls[3]).y, 0);
}

TEST_CASE_FIXTURE(Physical, "Lifts carry what stands on them, whoever moves them")
{
	Collider plate{.Size = {4, 0.5f, 4}, .Friction = 1};
	const Entity driven = MakeBody("Driven", {0, 0, 0}, plate, {.Kind = BodyKind::Kinematic, .Velocity = {1, 0.5f, 0}});
	const Entity moved = MakeBody("Moved", {10, 0, 0}, plate, {.Kind = BodyKind::Kinematic});
	const Entity still = Make("Still", {20, 0, 0}, plate); // No Body, and somebody moves it nevertheless.
	std::vector<Entity> boxes;
	for (int i = 0; i < 3; i++)
		boxes.push_back(MakeBody("Box", {i * 10, 0.75f, 0}, {.Friction = 1}));
	Step(10);
	for (int i = 0; i < 120; i++)
	{
		for (const Entity lift : {moved, still})
			Content.TryGet<Transform>(lift)->Position += vec3(1, 0.5f, 0) / 60.0f;
		Step();
	}
	CHECK_EQ(At(driven).x, doctest::Approx(130.0 / 60));
	CHECK_EQ(At(driven).y, doctest::Approx(65.0 / 60));
	for (int i = 0; i < 3; i++)
	{
		CHECK_EQ(At(boxes[i]).y, doctest::Approx((i == 0 ? 65.0 : 60.0) / 60 + 0.75).epsilon(0.05));
		CHECK_EQ(At(boxes[i]).x - i * 10, doctest::Approx(2.1).epsilon(0.1));
	}
	// They stop when nobody moves them any more.
	Step(120);
	CHECK_EQ(BodyOf(boxes[1]).Velocity.x, doctest::Approx(0));
	CHECK_EQ(At(moved).x, doctest::Approx(12));
}

TEST_CASE_FIXTURE(Physical, "A body is made up of the colliders below it, with the size that they have in the world")
{
	MakeFloor();
	const Entity group = Content.Create("Group");
	Content.Add(group, Transform{vec3(2, 0, 0), glm::angleAxis(glm::radians(90.0f), vec3(0, 1, 0)), vec3(2)});
	// A bar with a weight at one end: it tips over to that side.
	const Entity bar = Content.Create("Bar", group);
	Content.Add(bar, Transform{vec3(0, 1.5f, 0)});
	Content.Add(bar, Body());
	Content.Add(bar, Collider{.Size = {3, 0.2f, 0.4f}});
	const Entity weight = Make("Weight", {1.25f, 0.35f, 0}, {.Size = vec3(0.5f)}, bar);
	Make("Pillar", {2, 1, 0}, {.Size = {0.3f, 2, 0.3f}});
	Step(1);
	const std::optional<PhysicsHit> hit = Get().CastRay({2, 10, -2.5f}, {0, -1, 0}, 20);
	REQUIRE(hit);
	CHECK_EQ(Content.NameOf(hit->Part), "Weight");
	CHECK_EQ(Content.NameOf(hit->Thing), "Bar");
	CHECK_EQ(hit->Position.y, doctest::Approx(3 + 2 * 0.6).epsilon(0.01));
	Step(240);
	const auto placeOf = [&](Entity entity) { return vec3(WorldMatrix(Content, entity)[3]); };
	CHECK_LT(placeOf(weight).z, -1);
	CHECK_LT(placeOf(weight).y, placeOf(bar).y);
	CHECK_EQ(Content.TryGet<Transform>(weight)->Position, vec3(1.25f, 0.35f, 0));

	// A part goes its own way when it is taken off.
	const vec3 before = placeOf(weight);
	Content.Destroy(bar);
	const Entity loose = MakeBody("Loose", before + vec3(0, 3, 0), {.Size = vec3(1)});
	Step(120);
	CHECK_EQ(At(loose).y, doctest::Approx(0.5).epsilon(0.05));
}

TEST_CASE_FIXTURE(Physical, "Bounce and friction are those of the two that touch")
{
	Make("Floor", {0, -0.5f, 0}, {.Size = {400, 1, 40}, .Friction = 1});
	const Entity bouncing =
		MakeBody("Bouncing", {0, 2.5f, 0}, {.Shape = ColliderShape::Sphere, .Bounce = 1}, {.Damping = 0});
	const Entity sliding = MakeBody("Ice", {0, 0.5f, 5}, {.Friction = 0}, {.Damping = 0, .Velocity = {5, 0, 0}});
	const Entity stopping = MakeBody("Rubber", {0, 0.5f, 10}, {.Friction = 1}, {.Velocity = {5, 0, 0}});
	float highest = 0;
	for (int i = 0; i < 180; i++)
	{
		Step();
		if (i > 60)
			highest = std::max(highest, At(bouncing).y);
	}
	CHECK_EQ(highest, doctest::Approx(2.5).epsilon(0.08));
	CHECK_EQ(At(sliding).x, doctest::Approx(15).epsilon(0.02));
	CHECK_EQ(At(stopping).x, doctest::Approx(25 / (2 * 9.81)).epsilon(0.1)); // v² / 2µg
}

TEST_CASE_FIXTURE(Physical, "What is fast goes through thin walls unless it says so")
{
	Make("Wall", {10, 0, 0}, {.Size = {0.05f, 10, 10}});
	const Entity slow = MakeBody("Slow", {1, 2, 0}, {.Shape = ColliderShape::Sphere, .Radius = 0.05f},
		{.GravityScale = 0, .Velocity = {200, 0, 0}});
	const Entity fast = MakeBody("Fast", {1, -2, 0}, {.Shape = ColliderShape::Sphere, .Radius = 0.05f},
		{.GravityScale = 0, .IsFast = true, .Velocity = {200, 0, 0}});
	Step(10);
	CHECK_GT(At(slow).x, 20);
	CHECK_LT(At(fast).x, 10);
}

TEST_CASE_FIXTURE(Physical, "Triggers stop nothing and tell what is in them, whatever it is")
{
	for (const bool isFlat : {false, true})
	{
		CAPTURE(isFlat);
		Physics.reset();
		for (const Entity root : std::vector(Content.ChildrenOf(Entity::None)))
			Content.Destroy(root);
		if (isFlat)
			MakeFlat();
		Collider zone{.Size = {2, 2, 2}, .IsTrigger = true};
		const Entity still = Make("Zone", {0, 0, 0}, zone);
		const Entity ball = MakeBody("Ball", {0, 3, 0}, s_Ball);
		int begins = 0, stays = 0, ends = 0;
		for (int i = 0; i < 80; i++)
		{
			Step();
			Get().EachTouch(still,
				[&](const Touch& touch)
				{
					CHECK_EQ(touch.Other, ball);
					CHECK(touch.IsTrigger);
					(touch.Phase == TouchPhase::Begins ? begins : touch.Phase == TouchPhase::Stays ? stays : ends)++;
				});
		}
		CHECK_EQ(begins, 1);
		CHECK_GT(stays, 10);
		CHECK_EQ(ends, 1);
		CHECK_LT(At(ball).y, -4);
		Content.Destroy(ball);

		// Figures, things that are moved, and other triggers, also if none of them moves.
		const Entity figure = MakeFigure({0, 0, 0}, {.GravityScale = 0});
		Step(3);
		CHECK_EQ(TouchesOf(still), "Stays Figure (trigger); ");
		CHECK_EQ(TouchesOf(figure), "Stays Zone (trigger); ");
		Content.TryGet<Transform>(figure)->Position = {9, 0, 0};
		Step();
		CHECK_EQ(TouchesOf(still), "Ends Figure (trigger); ");
		const Entity lift = MakeBody("Lift", {0, 5, 0}, s_Box, {.Kind = BodyKind::Kinematic, .Velocity = {0, -4, 0}});
		Step(60);
		CHECK_EQ(TouchesOf(still), "Stays Lift (trigger); ");
		Content.Destroy(lift);
		Step();
		CHECK_EQ(TouchesOf(still), "Ends nothing (trigger); ");
		CHECK_EQ(TouchesOf(figure), "");

		// A trigger that moves notices what stands still.
		const Entity wall = Make("Wall", {20, 0, 0}, s_Box);
		const Entity feeler =
			MakeBody("Feeler", {15, 0, 0}, {.IsTrigger = true}, {.Kind = BodyKind::Kinematic, .Velocity = {5, 0, 0}});
		Step(60);
		CHECK_EQ(TouchesOf(feeler), "Stays Wall (trigger); ");
		CHECK_EQ(TouchesOf(wall), "Stays Feeler (trigger); ");
	}
}

TEST_CASE_FIXTURE(Physical, "Layers say what passes through what")
{
	Layers = {{"Player", {"Ghost"}}, {"Ghost", {"Ghost"}}, {"Wall", {}}};
	Make("Floor", {0, -0.5f, 0}, {.Size = {40, 1, 40}, .Layer = "Wall"});
	const Entity shelf = Make("Shelf", {0, 2, 0}, {.Size = {40, 0.2f, 40}, .Layer = "Ghost"});
	const auto drop = [&](float x, const char* layer)
	{ return MakeBody(layer, {x, 4, 0}, {.Shape = ColliderShape::Sphere, .Layer = layer}); };
	const Entity player = drop(0, "Player"), ghost = drop(3, "Ghost"), none = drop(6, ""), typo = drop(9, "Plaier");
	const Entity figure = MakeFigure({12, 4, 0}, {}, {.Shape = ColliderShape::Sphere, .Layer = "Player"});
	// Of a body with parts in several layers each part counts by itself.
	const Entity mixed = MakeBody("Mixed", {15, 4, 0}, {.Shape = ColliderShape::Sphere, .Layer = "Ghost"});
	Make("Hat", {0, 1, 0}, {.Shape = ColliderShape::Sphere, .Layer = "Wall"}, mixed);
	Step(180);
	CHECK_EQ(At(player).y, doctest::Approx(0.5).epsilon(0.05));
	CHECK_EQ(At(ghost).y, doctest::Approx(0.5).epsilon(0.05));
	CHECK_EQ(At(none).y, doctest::Approx(2.6).epsilon(0.05));
	CHECK_EQ(At(typo).y, doctest::Approx(2.6).epsilon(0.05));
	CHECK_EQ(At(figure).y, doctest::Approx(0.5).epsilon(0.05));
	CHECK_LT(At(mixed).y, 2);
	CHECK_GT(At(mixed).y, 0.4f);

	const auto hit = [&](PhysicsFilter filter) -> std::string
	{
		const auto found = Get().CastRay({-5, 10, 0}, {0, -1, 0}, 100, filter);
		return found ? Content.NameOf(found->Thing) : "";
	};
	CHECK_EQ(hit({}), "Shelf");
	CHECK_EQ(hit({.Layers = {"Wall"}}), "Floor");
	CHECK_EQ(hit({.Layers = {"Player"}}), "");
	CHECK_EQ(hit({.Layers = {"Player", "Wall"}, .Except = shelf}), "Floor");
	CHECK_EQ(hit({.Except = shelf}), "Floor");
}

TEST_CASE("What makes no sense in layers and shapes is refused with the reason")
{
	const auto layers = [](const char* text)
	{
		const Result<ProjectSettings> read = FromJson<ProjectSettings>(*ReadJson(text), "settings");
		return read ? "" : read.GetError().Message;
	};
	CHECK_EQ(
		layers(R"({"Name": "A", "CollisionLayers": [{"Name": "Wall"}, {"Name": "Ghost", "Ignores": ["Wall"]}]})"), "");
	CHECK_EQ(layers(R"({"Name": "A", "CollisionLayers": [{"Name": "Wall"}, {"Name": "Wall"}]})"),
		"settings: two CollisionLayers are named \"Wall\"");
	CHECK_EQ(layers(R"({"Name": "A", "CollisionLayers": [{"Name": "Wall", "Ignores": ["Goast"]}]})"),
		"settings: the CollisionLayer \"Wall\" ignores \"Goast\", which is not among them");
	const auto collider = [](const char* text)
	{
		const Result<Collider> read = FromJson<Collider>(*ReadJson(text), "Collider");
		return read ? "" : read.GetError().Message;
	};
	CHECK_EQ(collider(R"({"Shape": "Polygon", "Points": [[0, 0], [1, 0], [0, 1]]})"), "");
	CHECK_EQ(collider(R"({"Shape": "Polygon", "Points": [[0, 0], [0, 1], [1, 0]]})"), ""); // The other way round.
	CHECK_EQ(collider(R"({"Shape": "Polygon"})"), "Collider: the Polygon needs 3 to 32 points and has 0");
	CHECK_EQ(collider(R"({"Shape": "Polygon", "Points": [[0, 0], [2, 0], [2, 2], [1, 0.5], [0, 2]]})"),
		"Collider: the Polygon has a dent at 1, 0.5. Make it of several without dents");
	CHECK_EQ(collider(R"({"Shape": "Polygon", "Points": [[0, 0], [1, 1], [2, 2]]})"),
		"Collider: the Polygon has no area: its points lie on one line");
	CHECK_FALSE(collider(R"({"Shape": "Polygon", "Points": [[0, 2], [1, -1], [-1, 1], [1, 1], [-1, -1]]})").empty());
}

TEST_CASE_FIXTURE(Physical, "Platforms carry from above and let through from below")
{
	for (const bool isFlat : {false, true})
	{
		CAPTURE(isFlat);
		if (isFlat)
			MakeFlat({0, -9.81f, 0});
		const float x = isFlat ? 100.0f : 0;
		Make("Platform", {x, 2, 0}, {.Size = {8, 0.3f, 4}, .IsOneWay = true});
		const Entity above = MakeBody("Above", {x, 6, 0}, s_Box);
		const Entity below = MakeBody("Below", {x + 2, 0, 0}, s_Ball, {.Velocity = {0, 10, 0}});
		const Entity low = MakeBody("Low", {x - 2, 1, 0}, s_Ball, {.Velocity = {0, 4, 0}}); // Not high enough.
		float highest = 0;
		for (int i = 0; i < 240; i++)
		{
			Step();
			highest = std::max(highest, At(below).y);
		}
		CHECK_GT(highest, 4.8f);
		CHECK_EQ(At(above).y, doctest::Approx(2.65).epsilon(0.02));
		CHECK_EQ(At(below).y, doctest::Approx(2.65).epsilon(0.02));
		CHECK_LT(At(low).y, 0);

		const Entity figure = MakeFigure({x + 3.5f, 0.5f, 0}, {.Velocity = {0, 9, 0}});
		Step(100);
		CHECK_EQ(At(figure).y, doctest::Approx(2.95).epsilon(0.02));
		CHECK(Of(figure).IsOnGround);
		Of(figure).FallsThrough = true;
		Step(20);
		CHECK_LT(At(figure).y, 2.8f);
	}
}

TEST_CASE_FIXTURE(Physical, "A figure walks, jumps, is stopped by walls and slides down what is too steep")
{
	for (const bool isFlat : {false, true})
	{
		CAPTURE(isFlat);
		if (isFlat)
			MakeFlat({0, -9.81f, 0});
		const float x0 = isFlat ? 200.0f : 0;
		Make("Floor", {x0, -0.5f, 0}, {.Size = {40, 1, 40}});
		Make("Wall", {x0 + 5, 2, 0}, {.Size = {1, 4, 4}});
		const Entity figure = MakeFigure({x0, 1, 0});
		Step(60);
		CHECK(Of(figure).IsOnGround);
		CHECK_EQ(At(figure).y, doctest::Approx(0.8).epsilon(0.02));
		CHECK_EQ(Of(figure).GroundNormal.y, doctest::Approx(1));
		CHECK_EQ(Content.NameOf(Content.Find(Of(figure).Ground)), "Floor");
		CHECK_EQ(Of(figure).Velocity, vec3(0));

		Walk(figure, 3, 60);
		CHECK_EQ(At(figure).x, doctest::Approx(x0 + 3).epsilon(0.02));
		CHECK_EQ(Of(figure).Velocity.x, doctest::Approx(3));
		CHECK_FALSE(Of(figure).IsAtWall);
		Walk(figure, 3, 60);
		CHECK_EQ(At(figure).x, doctest::Approx(x0 + 4.2).epsilon(0.01));
		CHECK(Of(figure).IsAtWall);
		CHECK_EQ(Of(figure).Velocity.x, doctest::Approx(0));

		Of(figure).Velocity.y = 5;
		float highest = 0;
		int inAir = 0;
		for (int i = 0; i < 90; i++)
		{
			Step();
			highest = std::max(highest, At(figure).y);
			inAir += Of(figure).IsOnGround ? 0 : 1;
		}
		CHECK_EQ(highest - 0.8f, doctest::Approx(25 / (2 * 9.81)).epsilon(0.05));
		CHECK_EQ(inAir, doctest::Approx(2 * 5 / 9.81 * 60).epsilon(0.05));

		const Entity roof = Make("Roof", {x0 - 10, 2.5f, 0}, {.Size = {4, 1, 4}});
		const Entity low = MakeFigure({x0 - 10, 0.8f, 0}, {.Velocity = {0, 5, 0}});
		int atCeiling = 0;
		for (int i = 0; i < 30; i++)
		{
			Step();
			atCeiling += Of(low).IsAtCeiling ? 1 : 0;
			CHECK_LT(At(low).y, 1.23f);
		}
		CHECK_GE(atCeiling, 1);
		CHECK(Of(low).IsOnGround);
		Content.Destroy(roof);

		// Sixty degrees are too steep for it, thirty are not.
		for (const float angle : {30.0f, 60.0f})
		{
			CAPTURE(angle);
			const float x = x0 + (angle < 40 ? 100 : 130);
			const Entity slope = Make("Slope", {x, 0, 0}, {.Size = {20, 1, 4}});
			Content.TryGet<Transform>(slope)->Rotation = glm::angleAxis(glm::radians(angle), vec3(0, 0, 1));
			const Entity climber = MakeFigure({x, 2, 0});
			Step(30);
			const vec3 before = At(climber);
			Step(30);
			CHECK_EQ(Of(climber).IsOnGround, angle < 40);
			if (angle < 40)
			{
				CHECK_LT(glm::distance(At(climber), before), 0.01f);
				Walk(climber, 2, 30);
				CHECK_EQ(At(climber).y - before.y, doctest::Approx(std::tan(glm::radians(angle))).epsilon(0.1));
				Walk(climber, -4, 30); // Down as well, without a hop.
				CHECK(Of(climber).IsOnGround);
				CHECK_EQ(At(climber).y - before.y, doctest::Approx(-std::tan(glm::radians(angle))).epsilon(0.1));
			}
			else
				CHECK_LT(At(climber).y, before.y - 1);
		}
	}
}

TEST_CASE_FIXTURE(Physical, "A figure climbs steps, rides on what moves and pushes what is light")
{
	Make("Floor", {0, -0.5f, 0}, {.Size = {80, 1, 40}});
	for (int i = 0; i < 5; i++)
		Make("Step", {3 + i * 0.5f, 0.1f + i * 0.1f, 0}, {.Size = {0.5f, 0.2f + i * 0.2f, 4}});
	Make("Wall", {5.4f, 0.75f, 0}, {.Size = {0.3f, 1.5f, 4}});
	const Entity figure = MakeFigure({0, 0.8f, 0});
	Walk(figure, 2, 200); // Against the last one, which is half a metre higher.
	CHECK_EQ(At(figure).x, doctest::Approx(4.95).epsilon(0.01));
	CHECK_EQ(At(figure).y, doctest::Approx(1.8).epsilon(0.03));
	CHECK(Of(figure).IsOnGround);

	const Entity lift =
		MakeBody("Lift", {20, 0, 5}, {.Size = {4, 1, 4}}, {.Kind = BodyKind::Kinematic, .Velocity = {1, 0.5f, 0}});
	const Entity rider = MakeFigure({20, 1.32f, 5});
	Step(10);
	CHECK_EQ(Of(rider).Velocity.x, doctest::Approx(-1)); // It fell straight down, and the lift slides away below it.
	CHECK_EQ(At(rider).x, 20);
	Of(rider).Velocity = vec3(0);
	Step(110);
	CHECK_EQ(At(rider).x - 20, doctest::Approx(110.0 / 60).epsilon(0.01));
	CHECK_EQ(At(rider).y, doctest::Approx(1 + 0.5 + 0.8).epsilon(0.03));
	CHECK(Of(rider).IsOnGround);
	CHECK_LT(glm::length(Of(rider).Velocity), 0.01f);
	CHECK_EQ(Of(rider).GroundVelocity.x, doctest::Approx(1));
	for (const float speed : {-2.0f, 2.0f, -5.0f, 5.0f, 0.0f, -3.0f})
	{
		BodyOf(lift).Velocity = {speed, speed, 0};
		for (int i = 0; i < 10; i++)
		{
			Step();
			CHECK(Of(rider).IsOnGround);
			CHECK_EQ(At(rider).y - At(lift).y, doctest::Approx(1.3).epsilon(0.02));
		}
	}

	const Entity crate = MakeBody("Crate", {-3, 0.5f, 0}, s_Box, {.Mass = 5});
	const Entity rock = MakeBody("Rock", {-3, 1, 10}, {.Size = vec3(2)}, {.Mass = 5000});
	const Entity left = MakeFigure({-1, 0.8f, 0}), right = MakeFigure({-1, 0.8f, 10});
	for (int i = 0; i < 120; i++)
	{
		Of(left).Velocity.x = Of(right).Velocity.x = -2;
		Step();
	}
	CHECK_LT(At(crate).x, -3.5f);
	CHECK_GT(At(rock).x, -3.05f);
	CHECK_GT(At(right).x, -1.75f);
}

TEST_CASE_FIXTURE(Physical, "Figures are in each other's way, but not what they carry")
{
	MakeFloor();
	const Entity left = MakeFigure({-2, 0.8f, 0}), right = MakeFigure({2, 0.8f, 0});
	const Entity shield = Make("Shield", {0.5f, 0, 0}, {.Size = {0.2f, 1, 1}}, left);
	const Entity feeler = Make("Feeler", {0, 0, 0}, {.Size = vec3(1.8f), .IsTrigger = true}, left);
	const Entity ball = MakeBody("Ball", {0, 0.5f, 0}, s_Ball);
	Step();
	CHECK_EQ(TouchesOf(shield) + TouchesOf(feeler), "Begins Floor (trigger); ");
	for (int i = 0; i < 40; i++)
	{
		Of(left).Velocity.x = 2;
		Step();
	}
	CHECK_EQ(At(left).x, doctest::Approx(-2 + 80.0 / 60).epsilon(0.02)); // Its own shield does not hold it up.
	CHECK_GT(At(ball).x, 0.2f);                                          // It pushes the ball.
	Content.Destroy(ball);
	Content.Destroy(shield);
	for (int i = 0; i < 120; i++)
	{
		Of(left).Velocity.x = 2;
		Step();
	}
	CHECK_EQ(At(left).x, doctest::Approx(1.4).epsilon(0.02));
	CHECK_EQ(At(right).x, 2);
	CHECK(Of(left).IsAtWall);
	CHECK_EQ(TouchesOf(right), "Stays Floor; Stays Figure; Stays Feeler (trigger); ");
}

TEST_CASE_FIXTURE(Physical, "Seen from above a figure goes everywhere and slides along walls")
{
	MakeFlat(vec3(0));
	Make("Wall", {5, 0, 0}, {.Size = {1, 40, 1}});
	const Entity figure = MakeFigure({0, 0, 3}, {}, {.Shape = ColliderShape::Sphere});
	for (int i = 0; i < 120; i++)
	{
		Of(figure).Velocity = {3, 2, 0};
		Step();
	}
	CHECK_EQ(At(figure).x, doctest::Approx(4).epsilon(0.01));
	CHECK_EQ(At(figure).y, doctest::Approx(4).epsilon(0.02));
	CHECK_EQ(At(figure).z, 3);
	CHECK(Of(figure).IsAtWall);
	CHECK_FALSE(Of(figure).IsOnGround);
}

TEST_CASE_FIXTURE(Physical, "Over tiles everything goes as over one floor")
{
	MakeFlat();
	// 100 cells wide, over the seams of seven chunks.
	const Entity tiles = MakeTiles({std::string(100, '0'), std::string(100, '0')}, {0, -2});
	const Entity box = MakeBody("Box", {2, 0.5f, 0}, {.Friction = 0}, {.Damping = 0, .Velocity = {20, 0, 0}});
	const Entity ball = MakeBody(
		"Ball", {4, 0.5f, 0}, {.Shape = ColliderShape::Sphere, .Friction = 0}, {.Damping = 0, .Velocity = {25, 0, 0}});
	const Entity figure = MakeFigure({1, 0.52f, 0}, {}, {.Size = {0.8f, 1, 1}});
	float highest = 0;
	for (int i = 0; i < 180; i++)
	{
		Of(figure).Velocity.x = 8;
		Step();
		if (i > 5)
			highest = std::max({highest, At(box).y, At(ball).y, At(figure).y});
	}
	CHECK_LT(highest, 0.53f);
	CHECK_EQ(BodyOf(box).Velocity.x, doctest::Approx(20).epsilon(0.01));
	CHECK_EQ(BodyOf(ball).Velocity.x, doctest::Approx(25).epsilon(0.01));
	CHECK_EQ(At(figure).x, doctest::Approx(25).epsilon(0.02));

	// A hole is dug below it.
	const int column = static_cast<int>(At(figure).x);
	for (int x = column - 1; x <= column + 1; x++)
		for (int y = 0; y < 2; y++)
			Content.TryGet<TileMap>(tiles)->Put({x, y}, Tile::Nothing);
	Of(figure).Velocity = vec3(0);
	Step(60);
	CHECK_LT(At(figure).y, -3);
}

TEST_CASE_FIXTURE(Physical, "Nobody stands on the side of a ledge")
{
	MakeFlat();
	MakeTiles({"  0", "  0", "  0", "000"});
	for (const ColliderShape shape : {ColliderShape::Box, ColliderShape::Capsule, ColliderShape::Sphere})
		for (int i = 0; i < 12; i++) // From feet above the ledge to a head just above it, pushing against it.
		{
			CAPTURE(shape);
			CAPTURE(i);
			const Entity figure = MakeFigure({1.68f, 4.65f - i * 0.1f, 0}, {.Velocity = {3, 0, 0}},
				{.Shape = shape, .Size = {0.6f, 1, 1}, .Radius = 0.3f, .Height = 1});
			for (int j = 0; j < 60; j++)
			{
				Of(figure).Velocity.x = At(figure).x < 2.4f ? 3.0f : 0.0f;
				Step();
			}
			CHECK(Of(figure).IsOnGround);
			const float half = shape == ColliderShape::Sphere ? 0.3f : 0.5f;
			CHECK_EQ(At(figure).y - half, doctest::Approx(At(figure).x > 2.4f ? 4 : 1).epsilon(0.02));
			Content.Destroy(figure);
		}
}

TEST_CASE("The outline around points encloses them, and keeps the corners that matter")
{
	std::mt19937 random(3);
	std::uniform_real_distribution<float> anywhere(-1, 1);
	for (int round = 0; round < 50; round++)
	{
		std::vector<vec2> points;
		for (int i = 0; i < 40; i++)
			points.push_back({anywhere(random) * 3, anywhere(random) + 100});
		const std::vector<vec2> outline = OutlineAround(points), rough = OutlineAround(points, 5);
		REQUIRE(CheckOutline(outline));
		REQUIRE(CheckOutline(rough));
		CHECK_EQ(rough.size(), 5);
		CHECK_GT(TwiceTheArea(rough), TwiceTheArea(outline) * 0.6f);
		for (const vec2& point : points)
			for (size_t i = 0; i < outline.size(); i++) // Each is on the left of every side.
				REQUIRE_GT(TwiceTheArea(std::array{outline[i], outline[(i + 1) % outline.size()], point}), -1e-3f);
	}
	// Along a side there are no corners.
	CHECK_EQ(OutlineAround({{0, 0}, {1, 0}, {2, 0}, {2, 1}, {2, 2}, {1, 1}, {1, 1}, {0, 2}, {0, 1.000001f}}),
		std::vector<vec2>{{0, 0}, {2, 0}, {2, 2}, {0, 2}});
	CHECK_LT(OutlineAround({{0, 0}, {1, 1}, {2, 2}}).size(), 3);
	CHECK(OutlineAround({}).empty());
}

TEST_CASE("Tiles beside each other are one piece, and shapes of tiles turn with them")
{
	const auto describe = [](const SolidTiles& solids, const TileMap& map)
	{
		std::vector<SolidPiece> pieces;
		for (const TileChunk& chunk : map.Chunks)
			solids.PiecesOf(chunk, pieces);
		std::string out;
		for (const SolidPiece& piece : pieces)
		{
			out += std::format("{},{} to {},{}", piece.From.x, piece.From.y, piece.To.x, piece.To.y);
			for (const vec2& point : piece.Points)
				out += std::format(" ({} {})", point.x, point.y);
			out += "; ";
		}
		return out;
	};
	TileMap map;
	for (int x = -3; x < 5; x++)
		for (int y = 0; y < 2; y++)
			map.Put({x, y}, 4);
	for (int y = 2; y < 6; y++)
		map.Put({1, y}, 4);
	CHECK_EQ(describe({}, map), "-3,0 to 0,2; 0,0 to 5,2; 1,2 to 2,6; ");

	// Of a picture with four frames of 16 pixels: a slope, half a block, nothing, all of it.
	SpriteSheet sheet;
	sheet.CellSize = {16, 16};
	sheet.TileShapes = {{{0}, {{0, 16}, {16, 0}, {16, 16}}}, {{1}, {{0, 8}, {16, 8}, {16, 16}, {0, 16}}}, {{2}, {}}};
	const SolidTiles solids(sheet, {64, 16});
	map = {};
	for (int x = 0; x < 4; x++)
		map.Put({x, 0}, x);
	CHECK_EQ(
		describe(solids, map), "0,0 to 1,1 (1 0) (1 1) (0 0); 1,0 to 2,0.5 (1 0) (2 0) (2 0.5) (1 0.5); 3,0 to 4,1; ");
	// What is seen is what is solid: every way a tile can lie.
	for (int way = 0; way < 8; way++)
	{
		const Tile tile{0, (way & 1) != 0, (way & 2) != 0, (way & 4) != 0};
		CAPTURE(way);
		map = {};
		map.Put({0, 0}, tile.Pack());
		std::vector<SolidPiece> pieces;
		solids.PiecesOf(map.Chunks[0], pieces);
		REQUIRE_EQ(pieces.size(), 1);
		vec2 middle(0);
		for (const vec2& point : pieces[0].Points)
			middle += point / 3.0f;
		// In the frame it is the half on the right below: its middle is two thirds to the right and one third up.
		CHECK_LT(glm::distance(PlaceInFrame(tile, middle), vec2(2, 1) / 3.0f), 1e-5f);
	}
}

TEST_CASE_FIXTURE(Physical, "Up and down slopes of tiles a figure walks as on a hill, and tiles can be changed")
{
	const Tests::TemporaryFolder folder;
	REQUIRE(SavePng(folder / "Tiles.png", Image(64, 16)));
	Assets.Open(folder.Path());
	const AssetId texture = Assets.FindFile("Tiles.png")->Id;
	AnyValue settings = Assets.ReadValues(texture).Take();
	SpriteSheet& sheet = static_cast<TextureSettings*>(settings.Data())->Sheet;
	sheet.PixelsPerMetre = 16;
	sheet.CellSize = {16, 16};
	sheet.TileShapes = {{{1}, {{0, 16}, {16, 0}, {16, 16}}}, {{2}, {{0, 8}, {16, 8}, {16, 16}, {0, 16}}}};
	REQUIRE(Assets.WriteValues(texture, settings).IsOk());

	MakeFlat();
	const int down = Tile{1, true}.Pack();
	const Entity tiles =
		MakeTiles({"                    ", "   10               ", "  1000        2     ", "00000000000000000000"});
	TileMap& map = *Content.TryGet<TileMap>(tiles);
	map.Texture = texture;
	map.Put({5, 2}, down);
	map.Put({6, 1}, down);
	const Entity figure = MakeFigure({1, 1.6f, 0}, {.StepHeight = 0.2f}, {.Size = {0.6f, 1, 1}});
	Step(10);
	REQUIRE(Of(figure).IsOnGround);
	float highest = 0;
	for (int i = 0; i < 180; i++)
	{
		Of(figure).Velocity.x = 3;
		Step();
		CHECK(Of(figure).IsOnGround);
		highest = std::max(highest, At(figure).y);
	}
	CHECK_EQ(highest, doctest::Approx(3.5).epsilon(0.02));
	CHECK_EQ(At(figure).y, doctest::Approx(1.5).epsilon(0.02));
	Walk(figure, 3, 120);
	CHECK_EQ(At(figure).x, doctest::Approx(13.7).epsilon(0.01)); // Half a block is too high for it.

	// Another shape for the tiles, while it is played.
	sheet.TileShapes.push_back({{0}, {{0, 12}, {16, 12}, {16, 16}, {0, 16}}});
	REQUIRE(Assets.WriteValues(texture, settings).IsOk());
	Step(60);
	CHECK_EQ(At(figure).y, doctest::Approx(0.75).epsilon(0.02));
}

TEST_CASE_FIXTURE(Physical, "Along a wall of tiles a figure falls and jumps without catching on them")
{
	MakeFlat();
	std::vector<std::string> rows(40, "0       0");
	rows.back() = "000000000";
	MakeTiles(rows);
	const Entity figure = MakeFigure({2, 30, 0}, {}, {.Size = {0.8f, 1.6f, 1}});
	float slowest = 100;
	for (int i = 0; i < 90; i++)
	{
		const float before = Of(figure).Velocity.y;
		Of(figure).Velocity.x = -5; // Against the wall.
		Step();
		if (At(figure).y > 3)
			slowest = std::min(slowest, before - Of(figure).Velocity.y);
	}
	CHECK_EQ(slowest, doctest::Approx(10.0 / 60).epsilon(0.05));
	CHECK(Of(figure).IsAtWall);
	Step(120);
	CHECK(Of(figure).IsOnGround);
	CHECK_EQ(At(figure).y, doctest::Approx(1.8).epsilon(0.02));
}

TEST_CASE_FIXTURE(Physical, "Rays and shapes find what is in their way")
{
	for (const bool isFlat : {false, true})
	{
		CAPTURE(isFlat);
		Physics.reset();
		for (const Entity root : std::vector(Content.ChildrenOf(Entity::None)))
			Content.Destroy(root);
		if (isFlat)
			MakeFlat();
		const Entity box = Make("Box", {5, 0, 0}, {.Size = {2, 2, 2}});
		const Entity zone = Make("Zone", {2, 0, 0}, {.IsTrigger = true});
		const Entity ball = Make("Ball", {10, 0, 0}, s_Ball);
		const PhysicsWorld& physics = Get(); // Before the first step.

		const std::optional<PhysicsHit> hit = physics.CastRay(vec3(0), {3, 0, 0}, 100); // Its length does not count.
		REQUIRE(hit);
		CHECK_EQ(hit->Thing, box);
		CHECK_EQ(hit->Distance, doctest::Approx(4));
		CHECK_EQ(hit->Position.x, doctest::Approx(4));
		CHECK_EQ(hit->Normal.x, doctest::Approx(-1));
		CHECK_EQ(physics.CastRay(vec3(0), {1, 0, 0}, 100, {.SeesTriggers = true})->Thing, zone);
		CHECK_EQ(physics.CastRay(vec3(0), {1, 0, 0}, 100, {.Except = box})->Thing, ball);
		CHECK_FALSE(physics.CastRay(vec3(0), {1, 0, 0}, 3.9f));
		CHECK_FALSE(physics.CastRay(vec3(0), {0, 1, 0}, 100));
		CHECK_FALSE(physics.CastRay(vec3(0), vec3(0), 100));
		CHECK_EQ(physics.CastRay({5, 0, 0}, {1, 0, 0}, 100)->Thing, ball); // Not what it starts in.

		const std::optional<PhysicsHit> shape =
			physics.CastShape(s_Ball, vec3(0, 1.2f, 0), quat(1, 0, 0, 0), {1, 0, 0}, 100);
		REQUIRE(shape);
		CHECK_EQ(shape->Thing, box);
		CHECK_EQ(shape->Distance, doctest::Approx(4 - std::sqrt(0.25 - 0.04)).epsilon(0.02));
		CHECK_FALSE(physics.CastShape(s_Ball, vec3(0, 1.6f, 0), quat(1, 0, 0, 0), {1, 0, 0}, 100));
		CHECK_EQ(physics.CastShape(s_Ball, vec3(5, 0, 0), quat(1, 0, 0, 0), {1, 0, 0}, 100)->Distance, 0);
		CHECK_EQ(physics.Overlap({.Size = {20, 1, 1}}, vec3(0), quat(1, 0, 0, 0)), std::vector{box, ball});
		CHECK_EQ(
			physics.Overlap({.Size = {5, 1, 1}}, vec3(0), quat(1, 0, 0, 0), {.SeesTriggers = true}), std::vector{zone});
		CHECK(physics.Overlap({.Size = {5, 1, 1}}, vec3(0), quat(1, 0, 0, 0)).empty());
	}
}

TEST_CASE_FIXTURE(Physical, "A touch tells where, from which side and how fast")
{
	const Entity floor = MakeFloor();
	const Entity ball = MakeBody("Ball", {3, 5.5f, 1}, s_Ball, {.Damping = 0});
	for (int i = 0; i < 200 && Get().Touches().empty(); i++)
		Step();
	REQUIRE_EQ(Get().Touches().size(), 2);
	for (const Touch& touch : Get().Touches())
	{
		CHECK_EQ(touch.Phase, TouchPhase::Begins);
		CHECK_EQ(touch.Normal.y, touch.Thing == ball ? 1 : -1);
		CHECK_EQ(touch.Other, touch.Thing == ball ? floor : ball);
		CHECK_EQ(touch.Speed, doctest::Approx(std::sqrt(2 * 9.81 * 5)).epsilon(0.03));
		CHECK_LT(glm::distance(touch.Position, vec3(3, 0, 1)), 0.1f);
	}
	Step(200);
	REQUIRE(BodyOf(ball).IsAsleep);
	CHECK_EQ(TouchesOf(ball), "Stays Floor; "); // Also while it sleeps.
	Step();
	CHECK_EQ(TouchesOf(ball), "Stays Floor; ");
	Content.Destroy(ball);
	Step();
	CHECK_EQ(TouchesOf(floor), "Ends nothing; ");
	Step();
	CHECK_EQ(TouchesOf(floor), "");
}

TEST_CASE_FIXTURE(Physical, "Also in long steps stacks stand and nothing falls through the floor")
{
	MakeFloor();
	std::vector<Entity> boxes;
	for (int i = 0; i < 5; i++)
		boxes.push_back(MakeBody("Box", {0, 0.5f + i, 0}, s_Box));
	const Entity ball = MakeBody("Ball", {5, 10, 0}, s_Ball);
	for (int i = 0; i < 60; i++)
		Get().Step(0.1f);
	for (int i = 0; i < 5; i++)
		CHECK_LT(glm::distance(At(boxes[i]), vec3(0, 0.5f + i, 0)), 0.1f);
	CHECK_EQ(At(ball).y, doctest::Approx(0.5).epsilon(0.05));
}

TEST_CASE_FIXTURE(Physical, "Whatever changes in the tree, the same things are there as after a fresh start")
{
	// Nothing moves and nothing is stopped, so that only what belongs together makes a difference.
	Content.Add(Content.Create("Rules"), PhysicsRules{.Gravity = vec3(0)});
	Log::SetEcho(false); // Much of what comes about makes no sense, and is said.
	std::mt19937 random(7);
	const auto among = [&](size_t count) { return random() % count; };
	std::vector<Entity> all;
	int number = 0;
	const auto look = [&](const PhysicsWorld& physics)
	{
		std::string out;
		for (const Entity entity : all)
		{
			if (!Content.Has<Collider>(entity))
				continue;
			const vec3 at = vec3(WorldMatrix(Content, entity)[3]);
			std::vector<Entity> found = physics.Overlap(
				{.Shape = ColliderShape::Sphere, .Radius = 0.1f}, at, quat(1, 0, 0, 0), {.SeesTriggers = true});
			std::ranges::sort(found);
			for (const Entity thing : found)
				out += std::format("{} in {}, ", Content.NameOf(entity), Content.NameOf(thing));
			const auto hit = physics.CastRay(at + vec3(0, 0.2f, 0), {0, -1, 0}, 0.12f, {.SeesTriggers = true});
			out += hit ? Content.NameOf(hit->Part) + "; " : "nothing; ";
		}
		return out;
	};
	for (int round = 0; round < 400; round++)
	{
		for (size_t change = 0; change <= among(3); change++)
		{
			const Entity entity = all.empty() ? Entity::None : all[among(all.size())];
			const size_t kind = among(10);
			if (entity == Entity::None || (kind < 3 && all.size() < 40))
			{
				const Entity parent = among(3) == 0 ? Entity::None : entity;
				all.push_back(Content.Create(std::to_string(number++), parent));
				Content.Add(all.back(), Transform{vec3(among(1000), among(1000), 0) / 100.0f});
				if (among(3) != 0)
					Content.Add(all.back(), Collider{.Size = vec3(0.3f), .IsTrigger = true});
			}
			else if (kind == 3)
			{
				Content.Destroy(entity);
				std::erase_if(all, [&](Entity one) { return !Content.IsAlive(one); });
			}
			else if (kind < 6)
			{
				const Entity parent = among(4) == 0 ? Entity::None : all[among(all.size())];
				if (parent == Entity::None || !Content.IsInside(parent, entity))
					Content.SetParent(entity, parent);
			}
			else if (kind == 6)
				Content.Has<Body>(entity) ? Content.Remove<Body>(entity)
										  : void(Content.Add(entity, Body{.Kind = BodyKind::Kinematic}));
			else if (kind == 7)
				Content.Has<Collider>(entity)
					? Content.Remove<Collider>(entity)
					: void(Content.Add(entity, Collider{.Size = vec3(0.3f), .IsTrigger = true}));
			else if (kind == 8)
				Content.Has<Character>(entity) ? Content.Remove<Character>(entity)
											   : void(Content.Add(entity, Character()));
			else
				Content.TryGet<Transform>(entity)->Position += vec3(0.5f, 0, 0);
		}
		Step();
		if (round % 4 != 0)
			continue;
		const PhysicsWorld fresh(Content, Assets, Layers);
		REQUIRE_EQ(Get().Counts().Things, fresh.Counts().Things);
		REQUIRE_EQ(look(Get()), look(fresh));
	}
	Log::SetEcho(true);
}

TEST_CASE_FIXTURE(Physical, "What is carried and shrinks to nothing is not there any more, and comes back")
{
	const Entity wall = Make("Wall", vec3(0), s_Box);
	Step();
	Content.TryGet<Transform>(wall)->Position.x = 0.1f;
	Step();
	Content.TryGet<Transform>(wall)->Position.x = 0.2f;
	Content.TryGet<Transform>(wall)->Scale = vec3(0);
	Log::SetEcho(false);
	Step(3);
	CHECK_FALSE(Get().CastRay({0, 5, 0}, {0, -1, 0}, 10));
	Content.TryGet<Transform>(wall)->Scale = vec3(1);
	Step(3);
	CHECK(Get().CastRay({0, 5, 0}, {0, -1, 0}, 10));

	// So it is with what is below something, wherever it has gone meanwhile.
	const Entity parent = Content.Create("Parent"), ball = MakeBody("Ball", {5, 5, 0}, s_Ball);
	Content.Add(parent, Transform());
	Content.SetParent(ball, parent);
	Step();
	const vec3 before = At(ball);
	Content.TryGet<Transform>(parent)->Scale = vec3(0);
	Step(3);
	CHECK_EQ(At(ball), before);
	Content.TryGet<Transform>(parent)->Scale = vec3(1);
	Step(2);
	CHECK_LT(glm::distance(At(ball), before), 0.1f);
	CHECK(Get().CastRay(At(ball) + vec3(0, 2, 0), {0, -1, 0}, 10));
}

TEST_CASE_FIXTURE(Physical, "What a game has calculated wrong does no harm")
{
	Log::SetEcho(false); // Each is said.
	MakeFloor();
	const Entity rules = Content.Create("Rules");
	Content.Add(rules, PhysicsRules());
	const Entity box = MakeBody("Box", {0, 0.5f, 0}, s_Box), figure = MakeFigure({5, 0.8f, 0});
	const Entity lift = MakeBody("Lift", {10, 0.5f, 0}, s_Box, {.Kind = BodyKind::Kinematic});
	const Entity wall = Make("Wall", {-5, 0.5f, 0}, s_Box), part = Make("Part", {0, 1, 0}, s_Ball, box);
	const Entity roof =
		Make("Roof", {-10, 0, 0}, {.Shape = ColliderShape::Polygon, .Points = {{-1, 0}, {1, 0}, {0, 1}}});
	const Entity tiles = MakeTiles({"00"}, {15, 0});
	const std::vector<Entity> moving{box, figure, lift}, all{box, figure, lift, wall, roof, tiles};
	Step(60);
	const auto look = [&]
	{
		std::string out;
		for (const float x : {0.0f, 5.0f, 10.0f, -5.0f, -10.0f, 15.5f, 20.0f})
			if (const auto hit = Get().CastRay({x + 0.1f, 5, 0}, {0, -1, 0}, 10))
				out += std::format("{} at {:.1f}, ", Content.NameOf(hit->Part), hit->Position.y);
		for (const Entity entity : moving)
			out += std::format("{:.1f} {:.1f} {:.1f}; ", At(entity).x, At(entity).y, At(entity).z);
		return out;
	};
	const std::string before = look();
	CAPTURE(before);
	constexpr float None = std::numeric_limits<float>::quiet_NaN(), Endless = std::numeric_limits<float>::infinity();
	for (const float bad : {None, Endless, -Endless, 1e38f, -1e38f})
	{
		CAPTURE(bad);
		const auto check = [&](const std::string& what, const std::function<void()>& spoil)
		{
			CAPTURE(what);
			std::vector<Transform> places;
			for (const Entity entity : all)
				places.push_back(*Content.TryGet<Transform>(entity));
			spoil();
			Step(3);
			const std::vector<Entity> found = Get().Overlap({.Size = vec3(bad)}, vec3(bad), quat(1, 0, 0, 0));
			CHECK_LE(found.size(), all.size() + 2);
			Get().CastRay(vec3(bad), {0, -1, 0}, 10);
			Get().CastRay(vec3(0), {bad, -1, 0}, bad);
			Get().CastShape(s_Ball, vec3(0, bad, 0), quat(bad, 0, 0, 0), {0, -1, bad}, bad);
			for (const Entity entity : moving)
				CHECK_LT(glm::length(At(entity)), 1000.0f);
			// Everything is as before, once the numbers are right again.
			for (size_t i = 0; i < all.size(); i++)
				*Content.TryGet<Transform>(all[i]) = places[i];
			*Content.TryGet<Transform>(part) = {vec3(0, 1, 0)};
			*Content.TryGet<PhysicsRules>(rules) = {};
			*Content.TryGet<Collider>(wall) = s_Box;
			*Content.TryGet<Collider>(roof) = {.Shape = ColliderShape::Polygon, .Points = {{-1, 0}, {1, 0}, {0, 1}}};
			Content.TryGet<TileMap>(tiles)->CellSize = TileMap().CellSize;
			BodyOf(box) = {};
			BodyOf(lift) = {.Kind = BodyKind::Kinematic};
			Of(figure) = {};
			Step(30);
			CHECK_EQ(look(), before);
		};
		for (const Entity entity : {box, figure, lift, wall, part, roof, tiles})
			for (const char* field : {"place", "rotation", "scale"})
				check(Content.NameOf(entity) + "'s " + field,
					[&]
					{
						Transform& transform = *Content.TryGet<Transform>(entity);
						if (field == std::string("place"))
							transform.Position.x = bad;
						else if (field == std::string("rotation"))
							transform.Rotation.x = bad;
						else
							transform.Scale.y = bad;
					});
		check("Velocity", [&] { BodyOf(box).Velocity.y = BodyOf(lift).Velocity.x = Of(figure).Velocity.x = bad; });
		check("AngularVelocity", [&] { BodyOf(box).AngularVelocity.y = BodyOf(lift).AngularVelocity.x = bad; });
		check("Mass", [&] { BodyOf(box).Mass = Of(figure).Mass = bad; });
		check("GravityScale", [&] { BodyOf(box).GravityScale = Of(figure).GravityScale = bad; });
		check("Damping", [&] { BodyOf(box).Damping = BodyOf(box).AngularDamping = bad; });
		check("MaxSlope", [&] { Of(figure).MaxSlope = Of(figure).StepHeight = bad; });
		check("Strength", [&] { Of(figure).Strength = bad; });
		check("Gravity", [&] { Content.TryGet<PhysicsRules>(rules)->Gravity.y = bad; });
		check("Friction", [&] { Content.TryGet<Collider>(wall)->Friction = bad; });
		check("Bounce", [&] { Content.TryGet<Collider>(wall)->Bounce = bad; });
		check("Center", [&] { Content.TryGet<Collider>(wall)->Center.z = bad; });
		check("Size", [&] { Content.TryGet<Collider>(wall)->Size.y = bad; });
		check("Radius", [&] { *Content.TryGet<Collider>(wall) = {.Shape = ColliderShape::Sphere, .Radius = bad}; });
		check("Height", [&] { *Content.TryGet<Collider>(wall) = {.Shape = ColliderShape::Capsule, .Height = bad}; });
		check("Points", [&] { Content.TryGet<Collider>(roof)->Points[1].x = bad; });
		check("CellSize", [&] { Content.TryGet<TileMap>(tiles)->CellSize.x = bad; });
		check("a push", [&] { BodyOf(box).Push({0, bad, 0}); });
		check("a push somewhere", [&] { BodyOf(box).PushAt({0, 1, 0}, {bad, 0, 0}); });
		check("a force", [&] { BodyOf(box).Force({bad, 0, 0}); });
		check("a turn", [&] { BodyOf(box).Turn({0, bad, 0}); });
	}
}

TEST_CASE("The same game is the same to the last bit")
{
	const auto play = []
	{
		Physical game;
		game.MakeFlat();
		game.MakeTiles({"0          0", "0  00      0", "0       0  0", "000000000000"});
		std::vector<Entity> bodies;
		for (int i = 0; i < 40; i++)
			bodies.push_back(
				game.MakeBody("Body", {2 + i % 8, 5 + i / 8, i}, i % 2 ? s_Ball : s_Box, {.Mass = 1.0f + i}));
		const Entity figure = game.MakeFigure({5, 3, 0}, {.Velocity = {2, 3, 0}});
		std::vector<float> places;
		for (int i = 0; i < 200; i++)
		{
			if (i == 50)
				game.Content.Destroy(bodies[7]);
			if (i == 60)
				bodies[7] = game.MakeBody("New", {6, 9, 0}, s_Ball);
			game.Of(figure).Velocity.x = i % 40 < 20 ? 3.0f : -3.0f;
			game.Step();
			if (i == 50)
				continue;
			for (const Entity body : bodies)
				if (game.Content.IsAlive(body))
					places.insert(places.end(), {game.At(body).x, game.At(body).y});
			places.push_back(game.At(figure).x);
			places.push_back(static_cast<float>(game.Get().Touches().size()));
		}
		return places;
	};
	CHECK(play() == play());
}

// Measured by hand: TestStarter UnitTests --test-case="What physics costs" --no-skip
TEST_CASE("What physics costs" * doctest::skip())
{
	using Clock = std::chrono::steady_clock;
	const auto measure = [](const std::string& what, int count, const std::function<void()>& run)
	{
		std::vector<double> times;
		for (int i = 0; i < count; i++)
		{
			const Clock::time_point start = Clock::now();
			run();
			times.push_back(std::chrono::duration<double, std::milli>(Clock::now() - start).count());
		}
		const size_t slowest = std::ranges::max_element(times) - times.begin();
		std::ranges::sort(times);
		MESSAGE(what, ": ", times[times.size() / 2], " ms, at most ", times.back(), " ms, in run ", slowest);
	};
	{
		Physical game;
		game.MakeBody("Ball", vec3(0), s_Ball);
		measure("The first body", 20,
			[&]
			{
				game.Physics.reset();
				game.Get();
			});
	}
	{
		Physical game;
		for (int i = 0; i < 10000; i++)
			game.Make("Still", {i % 100 * 2, 0, i / 100 * 2}, s_Box);
		const Entity figure = game.MakeFigure({5, 2, 5});
		measure("10,000 still ones, to make them", 1, [&] { game.Get(); });
		measure("and a figure that walks over them, a step", 200, [&] { game.Walk(figure, 3, 1); });
		measure("and a bullet that comes and goes in each step", 200,
			[&]
			{
				const Entity bullet = game.MakeBody("Bullet", {5, 5, 5}, s_Ball);
				game.Step();
				game.Content.Destroy(bullet);
			});
	}
	for (const bool isFlat : {false, true})
	{
		Physical game;
		if (isFlat)
			game.MakeFlat();
		game.MakeFloor();
		for (int i = 0; i < 1000; i++)
			game.MakeBody("Body",
				isFlat ? vec3(i % 30 - 15 + 0.01f * (i % 7), 1 + i / 30 * 1.1f, 0)
					   : vec3(i % 10 + 0.01f * (i % 7), 1 + i / 100 * 1.1f, i / 10 % 10),
				i % 2 ? s_Ball : s_Box);
		measure(isFlat ? "1000 that fall on a heap in the plane, a step" : "1000 that fall on a heap, a step", 180,
			[&] { game.Step(); });
	}
	{
		Physical game;
		game.MakeFlat();
		std::vector<std::string> rows(200, std::string(2000, '0'));
		for (size_t i = 0; i < 2000 * 200 / 5; i++)
			rows[i * 7919 % 200][i * 104729 % 2000] = ' ';
		const Entity tiles = game.MakeTiles(rows);
		game.MakeBody("Ball", {5, 205, 0}, s_Ball);
		measure("A map of 400,000 cells with holes", 1, [&] { game.Get(); });
		measure("a step beside it", 100, [&] { game.Step(); });
		int x = 0;
		measure("a step in which one of its tiles changes", 100,
			[&]
			{
				game.Content.TryGet<TileMap>(tiles)->Put({x++, 5}, Tile::Nothing);
				game.Step();
			});
	}
}

TEST_SUITE_END();
