#pragma once
// A world with bodies in it that a test can step through.
#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Game/EngineTypes.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/SpriteComponents.h"
#include "Engine/World/Transform.h"
#include "Engine/World/World.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <format>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Engine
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

inline const Collider s_Ball{.Shape = ColliderShape::Sphere};
inline const Collider s_Box;

// Says how long something took: mostly, and at most.
inline void Measure(const std::string& what, int count, const std::function<void()>& run)
{
	using Clock = std::chrono::steady_clock;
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
}

} // namespace Engine
