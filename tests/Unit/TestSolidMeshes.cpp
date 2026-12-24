#include "Engine/Assets/BuiltIn.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Core/Log.h"
#include "Engine/Modelling/ModellingComponents.h"
#include "Engine/Physics/SolidShape.h"
#include "Engine/Render/Components.h"
#include "PhysicsFixture.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <numbers>

using namespace Engine;

TEST_SUITE_BEGIN("SolidMeshes");

namespace
{

const Collider s_Hull{.Shape = ColliderShape::Convex};
const Collider s_Triangles{.Shape = ColliderShape::Mesh};
constexpr double s_Pi = std::numbers::pi;

// Squares of `size` metres, each cut into two triangles, with its middle at 0.
EditMesh MakeGrid(int count, float size, const std::function<float(float x, float z)>& height)
{
	EditMesh mesh;
	for (int z = 0; z <= count; z++)
		for (int x = 0; x <= count; x++)
		{
			const vec2 at = (vec2(x, z) - static_cast<float>(count) / 2) * size;
			mesh.Points.emplace_back(at.x, height(at.x, at.y), at.y);
		}
	const auto width = static_cast<uint32_t>(count + 1);
	for (uint32_t z = 0; z + 1 < width; z++)
		for (uint32_t x = 0; x + 1 < width; x++)
		{
			const uint32_t at = z * width + x;
			// Not all of them the same way round, as they are never.
			if ((x + z) % 2)
			{
				mesh.Triangles.push_back({.At = {at, at + width, at + 1}});
				mesh.Triangles.push_back({.At = {at + 1, at + width, at + width + 1}});
			}
			else
			{
				mesh.Triangles.push_back({.At = {at, at + width, at + width + 1}});
				mesh.Triangles.push_back({.At = {at, at + width + 1, at + 1}});
			}
		}
	return mesh;
}
float Hills(float x, float z)
{
	return std::sin(x * 0.5f) * 0.4f + std::cos(z * 0.4f) * 0.3f;
}

EditMesh MakeBox(vec3 from, vec3 to)
{
	EditMesh mesh;
	for (int i = 0; i < 8; i++)
		mesh.Points.emplace_back(i & 1 ? to.x : from.x, i & 2 ? to.y : from.y, i & 4 ? to.z : from.z);
	constexpr std::array<std::array<uint32_t, 4>, 6> sides = {
		{{0, 4, 6, 2}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 2, 3, 1}, {4, 5, 7, 6}}};
	for (const auto& [a, b, c, d] : sides)
	{
		mesh.Triangles.push_back({.At = {a, b, c}});
		mesh.Triangles.push_back({.At = {a, c, d}});
	}
	return mesh;
}

struct Meshed : Physical
{
	Entity Show(const std::string& name, const vec3& at, EditMesh mesh, Entity parent = Entity::None)
	{
		const Entity entity = Content.Create(name, parent);
		Content.Add(entity, Transform{at});
		Content.Add(entity, MeshRenderer());
		Content.Add(entity, EditableMesh{std::move(mesh)});
		return entity;
	}
	Entity Show(const std::string& name, const vec3& at, AssetId mesh, Entity parent = Entity::None)
	{
		const Entity entity = Content.Create(name, parent);
		Content.Add(entity, Transform{at});
		Content.Add(entity, MeshRenderer{.Mesh = mesh});
		return entity;
	}
	size_t CountWarnings(std::string_view words) const // Since the test began.
	{
		size_t count = 0;
		for (const LogEntry& entry : Log::ReadAfter(m_Before))
			count += entry.Message.find(words) != std::string::npos;
		return count;
	}
	SolidMeshes& Kept() { return Assets.Kept<SolidMeshes>(); }
	Result<SolidShape> MeasureOf(Entity entity)
	{
		const Collider& collider = *Content.TryGet<Collider>(entity);
		std::vector<MeshSource> sources;
		MeshFinder(Content).Find(entity, collider, sources);
		const ShownMeshes shown{Kept(), sources};
		return Measure(collider, WorldMatrix(Content, entity), FindRules(Content).Rules.IsFlat, &shown);
	}
	std::string FailureOf(Entity entity)
	{
		const Result<SolidShape> measured = MeasureOf(entity);
		return measured ? "nothing" : measured.GetError().Message;
	}
	// How high the first thing lies there, looked at from above.
	float HeightAt(float x, float z)
	{
		const std::optional<PhysicsHit> hit = Get().CastRay({x, 50, z}, {0, -1, 0}, 100);
		return hit ? hit->Position.y : -100;
	}

private:
	uint64_t m_Before = Log::LastNumber();
};

} // namespace

TEST_CASE_FIXTURE(Meshed, "A hull falls, rolls and rests as what it is around")
{
	MakeFloor();
	const Entity crate = Show("Crate", {0, 3, 0}, BuiltInMesh("Cube"));
	const Entity ball = Show("Ball", {4, 3, 0}, BuiltInMesh("Sphere"));
	const Entity cone = Show("Cone", {-4, 3, 0}, BuiltInMesh("Cone"));
	for (const Entity entity : {crate, ball, cone})
	{
		Content.Add(entity, s_Hull);
		Content.Add(entity, Body());
	}
	Step(240);
	CHECK_EQ(At(crate).y, doctest::Approx(0.5).epsilon(0.02));
	CHECK_EQ(At(ball).y, doctest::Approx(0.5).epsilon(0.03));
	CHECK_EQ(At(cone).y, doctest::Approx(0.5).epsilon(0.03));
	CHECK(BodyOf(crate).IsAsleep);
	CHECK(BodyOf(cone).IsAsleep);

	const Result<SolidShape> cube = MeasureOf(crate);
	REQUIRE(cube.IsOk());
	CHECK_EQ(cube->Meshes[0].Solid->Points.size(), 8);
	CHECK_EQ(cube->Meshes[0].Solid->Edges.size(), 12); // Without the diagonals of its sides.
	CHECK_EQ(cube->Meshes[0].Solid->Thickness(vec3(1, 2, 3)), doctest::Approx(1));
	CHECK_EQ(cube->Half.x, doctest::Approx(0.5));

	// All the lines of what has corners are drawn, also where it is thin. Of the side of a pillar only some.
	CHECK_EQ(cube->Meshes[0].Solid->Lines().size(), 12);
	const Entity pole = Show("Pole", {8, 3, 0}, MakeBox({0, 0, 0}, {0.02f, 3, 0.02f}));
	const Entity pillar = Show("Pillar", {12, 3, 0}, BuiltInMesh("Cylinder"));
	Content.Add(pole, s_Hull);
	Content.Add(pillar, s_Hull);
	CHECK_EQ(MeasureOf(pole)->Meshes[0].Solid->Lines().size(), 12);
	const Result<SolidShape> round = MeasureOf(pillar);
	const SolidMesh& hull = *round->Meshes[0].Solid;
	const size_t corners = hull.Points.size(); // Half of them around each end.
	CHECK_EQ(hull.Edges.size(), corners + corners / 2);
	CHECK_GT(hull.Lines().size(), corners + 6);
	CHECK_LT(hull.Lines().size(), corners + 24);
	Content.TryGet<Collider>(pillar)->Shape = ColliderShape::Mesh;
	const size_t drawn = MeasureOf(pillar)->Meshes[0].Solid->Lines().size();
	CHECK_GT(drawn, corners + 6);
	CHECK_LT(drawn, corners * 2 + 72); // The lids are made of triangles, and are not joined to the side.
}

TEST_CASE_FIXTURE(Meshed, "Size, turn and mirroring count for hulls and for triangles")
{
	// A step: it is 1 m high on its left side and 2 m on its right.
	EditMesh step = MakeBox({-1, 0, -1}, {0, 1, 1});
	const EditMesh high = MakeBox({0, 0, -1}, {1, 2, 1});
	const auto offset = static_cast<uint32_t>(step.Points.size());
	step.Points.insert(step.Points.end(), high.Points.begin(), high.Points.end());
	for (EditTriangle triangle : high.Triangles)
	{
		for (uint32_t& at : triangle.At)
			at += offset;
		step.Triangles.push_back(triangle);
	}
	const Entity entity = Show("Step", vec3(0), step);
	Content.Add(entity, s_Triangles);
	const auto place = [&](const Transform& transform, const Collider& collider)
	{
		*Content.TryGet<Transform>(entity) = transform;
		*Content.TryGet<Collider>(entity) = collider;
		Physics.reset();
	};
	CHECK_EQ(HeightAt(-0.5f, 0.3f), doctest::Approx(1));
	CHECK_EQ(HeightAt(0.5f, 0.3f), doctest::Approx(2));
	CHECK_EQ(HeightAt(1.5f, 0.3f), -100);
	place({.Position = {5, 1, 0}, .Scale = {3, 2, 1}}, s_Triangles);
	CHECK_EQ(HeightAt(5 - 2.5f, 0.3f), doctest::Approx(3));
	CHECK_EQ(HeightAt(5 + 2.5f, 0.3f), doctest::Approx(5));
	place({.Scale = {-1, 1, 1}}, s_Triangles);
	CHECK_EQ(HeightAt(-0.5f, 0.3f), doctest::Approx(2));
	CHECK_EQ(HeightAt(0.5f, 0.3f), doctest::Approx(1));
	place({.Scale = {-2, 0.5f, 1}}, s_Triangles);
	CHECK_EQ(HeightAt(-1.5f, 0.3f), doctest::Approx(1));
	CHECK_EQ(HeightAt(1.5f, 0.3f), doctest::Approx(0.5));
	place({.Rotation = glm::angleAxis(glm::radians(90.0f), vec3(0, 1, 0)), .Scale = vec3(2)}, s_Triangles);
	CHECK_EQ(HeightAt(0.3f, 1), doctest::Approx(2)); // What was at its left is in front.
	CHECK_EQ(HeightAt(0.3f, -1), doctest::Approx(4));
	// The hull has no step.
	place({}, s_Hull);
	CHECK_EQ(HeightAt(-0.5f, 0.3f), doctest::Approx(1.5).epsilon(0.02));
	place({.Scale = {-2, 3, 1}}, s_Hull);
	CHECK_EQ(HeightAt(1, 0.3f), doctest::Approx(4.5).epsilon(0.02));
	CHECK_EQ(HeightAt(-1, 0.3f), doctest::Approx(6).epsilon(0.02));

	// In a parent that is stretched one way it is skewed.
	const Entity parent = Content.Create("Parent");
	Content.Add(parent, Transform{.Scale = {4, 1, 1}});
	Content.SetParent(entity, parent);
	const quat turned = glm::angleAxis(glm::radians(45.0f), vec3(0, 1, 0));
	for (const Collider& collider : {s_Triangles, s_Hull})
	{
		place({.Rotation = turned}, collider);
		const auto heightAt = [&](vec2 at) // A place on the step, as the step sees it.
		{
			const vec3 there(WorldMatrix(Content, entity) * vec4(at.x, 0, at.y, 1));
			return HeightAt(there.x, there.z);
		};
		CHECK_EQ(heightAt({0.95f, 0.9f}), doctest::Approx(2).epsilon(0.02));
		CHECK_EQ(heightAt({0.95f, -0.9f}), doctest::Approx(2).epsilon(0.02));
		CHECK_EQ(
			heightAt({-0.9f, 0.9f}), doctest::Approx(collider.Shape == ColliderShape::Mesh ? 1 : 1.1).epsilon(0.02));
		CHECK_EQ(heightAt({1.1f, 0}), -100);
	}
}

TEST_CASE_FIXTURE(Meshed, "A model of many parts is solid as a whole, but for what is solid in a way of its own")
{
	const Entity model = Content.Create("Model");
	Content.Add(model, Transform{vec3(10, 0, 0)});
	Content.Add(model, s_Triangles);
	Show("Ground", {0, 0, 0}, MakeBox({-4, -1, -4}, {4, 0, 4}), model);
	const Entity house = Show("House", {2, 0, 0}, MakeBox({-1, 0, -1}, {1, 3, 1}), model);
	Show("Chimney", {0, 3, 0}, BuiltInMesh("Cube"), house);
	const Entity door = Show("Door", {-2, 0, 0}, MakeBox({-0.5f, 0, -0.5f}, {0.5f, 2, 0.5f}), model);
	Content.Add(door, Collider{.IsTrigger = true});
	Show("Handle", {0, 4, 0}, BuiltInMesh("Cube"), door); // Belongs to the door.

	CHECK_EQ(HeightAt(7, 0), doctest::Approx(0));
	CHECK_EQ(HeightAt(12.8f, 0), doctest::Approx(3));
	CHECK_EQ(HeightAt(12, 0), doctest::Approx(3.5));
	CHECK_EQ(HeightAt(8, 0), doctest::Approx(0));
	const std::optional<PhysicsHit> hit = Get().CastRay({12, 50, 0}, {0, -1, 0}, 100);
	REQUIRE(hit);
	CHECK_EQ(hit->Thing, model);
	CHECK_EQ(hit->Part, model);
	CHECK_EQ(Get().Counts().Things, 2);

	// It follows what happens below it: a part that is moved, one that is taken away, one that gets another mesh.
	Content.TryGet<Transform>(house)->Position.y = 1;
	Step();
	CHECK_EQ(HeightAt(12, 0), doctest::Approx(4.5));
	Content.TryGet<EditableMesh>(house)->Content = MakeBox({-1, 0, -1}, {1, 5, 1});
	Step();
	CHECK_EQ(HeightAt(12.8f, 0), doctest::Approx(6));
	Content.Destroy(house);
	Step();
	CHECK_EQ(HeightAt(12, 0), doctest::Approx(0));

	// One hull goes around all of it.
	Content.TryGet<Collider>(model)->Shape = ColliderShape::Convex;
	Show("Tower", {0, 0, 0}, MakeBox({-0.5f, 0, -0.5f}, {0.5f, 4, 0.5f}), model);
	Step();
	CHECK_EQ(HeightAt(10, 0), doctest::Approx(4).epsilon(0.01));
	CHECK_GT(HeightAt(12, 0), 1.5f);
	CHECK_EQ(MeasureOf(model)->Meshes.size(), 1);
}

TEST_CASE_FIXTURE(Meshed, "What is worked out from a mesh is shared, kept and renewed")
{
	MakeFloor();
	const EditableMesh crate{MakeBox(vec3(-0.5f), vec3(0.5f))};
	std::vector<Entity> crates;
	for (int i = 0; i < 100; i++)
	{
		const Entity entity = Content.Create("Crate");
		Content.Add(entity, Transform{.Position = {i % 10 * 3, 1 + i / 10 * 2, i % 7},
								.Rotation = FromEulerDegrees({i * 7, i * 13, 0}),
								.Scale = vec3(1.0f + 0.01f * i, 1, 1)});
		Content.Add(entity, MeshRenderer());
		Content.Add(entity, crate);
		Content.Add(entity, s_Hull);
		Content.Add(entity, Body());
		crates.push_back(entity);
	}
	Get();
	CHECK_EQ(Kept().CountMade(), 1);
	Physics.reset(); // The game is begun again.
	Step(10);
	const std::unique_ptr<World> copy = Content.Copy();
	const PhysicsWorld other(*copy, Assets, Layers);
	CHECK_EQ(Kept().CountMade(), 1);

	Content.TryGet<EditableMesh>(crates[5])->Content = MakeBox(vec3(-1), vec3(1));
	Step();
	CHECK_EQ(Kept().CountMade(), 2);
	CHECK_EQ(MeasureOf(crates[5])->Half.y, doctest::Approx(1));
	CHECK_EQ(MeasureOf(crates[6])->Half.y, doctest::Approx(0.5));
	// Walls that are stretched alike have the same triangles, however they are turned.
	for (int i = 0; i < 20; i++)
	{
		const Entity wall = Show("Wall", {i * 5, 30, 0}, BuiltInMesh("Cube"));
		Content.TryGet<Transform>(wall)->Rotation = FromEulerDegrees({0, i * 17, 0});
		Content.TryGet<Transform>(wall)->Scale = {4, 3, 0.2f};
		Content.Add(wall, s_Triangles);
	}
	Step();
	CHECK_LE(Kept().CountMade(), 4); // Rounding may make two of one.
}

TEST_CASE_FIXTURE(Meshed, "Another mesh can stand in for what is seen")
{
	const Entity entity = Show("Detailed", {0, 0, 0}, MakeBox({-3, 0, -3}, {3, 4, 3}));
	Content.Add(entity, Collider{.Shape = ColliderShape::Convex, .Mesh = BuiltInMesh("Cube")});
	CHECK_EQ(HeightAt(0, 0), doctest::Approx(0.5));
	CHECK_EQ(HeightAt(2, 0), -100);
	Content.TryGet<Collider>(entity)->Mesh = {};
	Step();
	CHECK_EQ(HeightAt(2, 0), doctest::Approx(4));

	// Also for who asks what is somewhere.
	const Collider cube{.Shape = ColliderShape::Convex, .Mesh = BuiltInMesh("Cube")};
	const quat straight(1, 0, 0, 0);
	const std::optional<PhysicsHit> below = Get().CastShape(cube, {0, 10, 0}, straight, {0, -1, 0}, 20);
	REQUIRE(below);
	CHECK_EQ(below->Distance, doctest::Approx(5.5).epsilon(0.01));
	CHECK_EQ(Get().Overlap(cube, {3.4f, 1, 0}, straight).size(), 1);
	CHECK(Get().Overlap(cube, {3.6f, 1, 0}, straight).empty());
	CHECK(Get().Overlap(s_Hull, {0, 1, 0}, straight).empty()); // It names none.
	// The walls of a house are noticed also by what is mostly inside of it.
	Content.TryGet<Collider>(entity)->Shape = ColliderShape::Mesh;
	Step();
	CHECK_EQ(Get().Overlap({.Size = vec3(6.5f, 1, 1)}, {0, 2, 0}, straight).size(), 1);
	CHECK(Get().Overlap({.Size = vec3(5, 1, 1)}, {0, 2, 0}, straight).empty());
}

TEST_CASE_FIXTURE(Meshed, "Meshes that nothing can be made of are told about, with what would be right")
{
	const auto failureOf = [&](EditMesh mesh, const Collider& collider)
	{
		const Entity entity = Show("Wrong", vec3(0), std::move(mesh));
		Content.Add(entity, collider);
		return FailureOf(entity);
	};
	const auto flat = [](float, float) { return 0.0f; };
	CHECK_EQ(failureOf(MakeGrid(4, 1, flat), s_Hull),
		"its mesh is flat, and there is no hull around what has no thickness. Take a Mesh or a Box");
	CHECK_EQ(failureOf(MakeGrid(4, 1, [](float x, float z) { return x * 0.3f + z * 0.7f; }), s_Hull),
		"its mesh is flat, and there is no hull around what has no thickness. Take a Mesh or a Box");
	CHECK_EQ(failureOf(MakeGrid(4, 1, flat), s_Triangles), "nothing");
	CHECK_EQ(failureOf({}, s_Hull), "its mesh is empty");
	CHECK_EQ(failureOf({}, s_Triangles), "its mesh is empty");
	EditMesh line;
	line.Points = {{0, 0, 0}, {1, 0, 0}, {2, 0, 0}};
	line.Triangles = {{.At = {0, 1, 2}}};
	CHECK_EQ(failureOf(line, s_Triangles), "none of the triangles of its mesh has an area");
	CHECK_NE(failureOf(line, s_Hull), "nothing");
	EditMesh lost = MakeBox(vec3(-1), vec3(1));
	lost.Points[0].x = std::numeric_limits<double>::quiet_NaN();
	CHECK_EQ(failureOf(lost, s_Triangles), "nothing"); // Those that are left are there.
	for (dvec3& point : lost.Points)
		point.x = std::numeric_limits<double>::infinity();
	CHECK_EQ(failureOf(lost, s_Triangles), "its mesh has no triangle whose corners are anywhere");
	CHECK_EQ(failureOf(MakeBox(vec3(0), vec3(1, 1, 1e-4f)), s_Hull), "its Collider is too small to be solid: 0.0001 m");

	const Entity bare = Content.Create("Bare");
	Content.Add(bare, s_Hull);
	CHECK_EQ(FailureOf(bare),
		"its Collider is made from a mesh, but it shows none. Name one in its Mesh, or take another Shape");
	const Entity gone = Content.Create("Gone");
	Content.Add(gone, Collider{.Shape = ColliderShape::Mesh, .Mesh = {0x1234}});
	CHECK_EQ(FailureOf(gone), "its mesh 0000000000001234 is not there any more");
	const Entity nothing = Show("Nothing", vec3(0), BuiltInMesh("Cube"));
	Content.TryGet<Transform>(nothing)->Scale = {1, 0, 1};
	Content.Add(nothing, s_Triangles);
	CHECK_EQ(FailureOf(nothing), "its Collider is scaled to nothing");

	Step(3); // None of them stops the game.
	CHECK_EQ(CountWarnings("Bare: its Collider is made from a mesh"), 1);

	// A few bad triangles do no harm, and are told of once however many show the mesh.
	EditMesh spoilt = MakeBox(vec3(-1), vec3(1));
	spoilt.Triangles.push_back({.At = {0, 0, 3}});
	spoilt.Triangles.push_back({.At = {0, 3, 99}});
	const EditableMesh shared{spoilt};
	for (int i = 0; i < 3; i++)
	{
		const Entity entity = Content.Create("Spoilt");
		Content.Add(entity, Transform{vec3(20, 0, i * 5)});
		Content.Add(entity, MeshRenderer());
		Content.Add(entity, shared);
		Content.Add(entity, s_Triangles);
	}
	Step();
	CHECK_EQ(HeightAt(20, 5), doctest::Approx(1));
	CHECK_EQ(CountWarnings("2 of the 14 triangles of its modelled mesh have no area"), 1);
}

TEST_CASE_FIXTURE(Meshed, "Triangles do not fall, and say what would")
{
	MakeFloor();
	const Entity rock = Show("Rock", {0, 5, 0}, BuiltInMesh("Sphere"));
	Content.Add(rock, s_Triangles);
	Content.Add(rock, Body());
	Step(30);
	CHECK_LT(At(rock).y, 4.5f); // It falls, and is not solid.
	CHECK_EQ(CountWarnings("Rock: its Collider is a Mesh, whose triangles cannot fall. Take a Convex"), 1);
	Step(60);
	CHECK_LT(At(rock).y, -1);
	*Content.TryGet<Transform>(rock) = {.Position = {0, 5, 0}};
	Content.TryGet<Collider>(rock)->Shape = ColliderShape::Convex;
	Step(240);
	CHECK_GT(At(rock).y, 0.4f);
}

TEST_CASE_FIXTURE(Meshed, "Triangles can be carried about, and carry others")
{
	// A bowl on a lift, a second one that a script moves, and beside them walls that are triangles as well.
	const auto bowl = [](float x, float z) { return (x * x + z * z) * 0.2f; };
	const Entity lift = Show("Lift", vec3(0), MakeGrid(8, 0.5f, bowl));
	Content.Add(lift, s_Triangles);
	Content.Add(lift, Body{.Kind = BodyKind::Kinematic, .Velocity = {0, 1, 0}});
	const Entity moved = Show("Moved", {10, 0, 0}, MakeGrid(8, 0.5f, bowl));
	Content.Add(moved, s_Triangles);
	const Entity wall = Show("Wall", {0, 2, 0}, MakeBox({-1, -3, -9}, {9, 4, -1}));
	Content.Add(wall, s_Triangles);
	const Entity ball = MakeBody("Ball", {0.5f, 1, 0}, {.Shape = ColliderShape::Sphere, .Radius = 0.2f});
	const Entity box = MakeBody("Box", {10, 1, 0}, {.Size = vec3(0.4f)});
	// A trigger of triangles goes through all of it. It notices bodies, but not other triangles.
	const Entity net = Show("Net", {0, 0, 0}, MakeGrid(4, 4, [](float, float) { return 0.0f; }));
	Content.Add(net, Collider{.Shape = ColliderShape::Mesh, .IsTrigger = true});
	Content.Add(net, Body{.Kind = BodyKind::Kinematic, .Velocity = {0, 2, 0}});
	bool hasNoticed = false;
	for (int i = 0; i < 180; i++)
	{
		Content.TryGet<Transform>(moved)->Position += vec3(0, 1.0f / 60, 0);
		Step();
		hasNoticed |= TouchesOf(net).find("Ball (trigger)") != std::string::npos;
		CHECK_EQ(TouchesOf(net).find("Wall"), std::string::npos);
	}
	CHECK(hasNoticed);
	CHECK_EQ(At(lift).y, doctest::Approx(3));
	CHECK_EQ(At(ball).y, doctest::Approx(3.2).epsilon(0.03));
	CHECK_LT(std::abs(At(ball).x), 0.5f);
	CHECK_EQ(At(box).y, doctest::Approx(3.2).epsilon(0.05));
}

TEST_CASE_FIXTURE(Meshed, "Balls roll over a floor of triangles as over one plate")
{
	const Entity floor = Show("Floor", vec3(0), MakeGrid(40, 0.5f, [](float, float) { return 0.0f; }));
	Content.Add(floor, s_Triangles);
	const Entity plate = Make("Plate", {0, -0.5f, 100}, {.Size = {40, 1, 40}});
	CHECK(plate != Entity::None);
	struct Roller
	{
		Entity Here, There;
	};
	std::vector<Roller> rollers;
	for (const Collider& collider : {Collider{.Shape = ColliderShape::Sphere, .Radius = 0.3f},
			 Collider{.Shape = ColliderShape::Convex, .Mesh = BuiltInMesh("Sphere")},
			 Collider{.Size = vec3(0.6f), .Friction = 0}})
	{
		const float z = -5 + 4.0f * static_cast<float>(rollers.size());
		const float y = collider.Shape == ColliderShape::Convex ? 0.5f : 0.3f;
		const Body body{.Damping = 0, .AngularDamping = 0, .Velocity = {4, 0, 1}};
		rollers.push_back(
			{MakeBody("Here", {-8, y, z}, collider, body), MakeBody("There", {-8, y, 100 + z}, collider, body)});
	}
	for (int i = 0; i < 200; i++)
	{
		Step();
		for (const Roller& roller : {rollers[0], rollers[2]})
		{
			// Where the corners of triangles meet, Jolt may lift it by half a millimetre for a step.
			CHECK_LT(std::abs(At(roller.Here).y - At(roller.There).y), 0.001f);
			CHECK_LT(glm::distance(vec2(BodyOf(roller.Here).Velocity.x, BodyOf(roller.Here).Velocity.z),
						 vec2(BodyOf(roller.There).Velocity.x, BodyOf(roller.There).Velocity.z)),
				0.01f);
		}
		CHECK_LT(std::abs(BodyOf(rollers[1].Here).Velocity.y), 0.3f); // It has corners itself.
	}
	CHECK_GT(At(rollers[0].Here).x, 0);
	CHECK_GT(At(rollers[2].Here).x, 5);
}

TEST_CASE_FIXTURE(Meshed, "Over a landscape of triangles a ball rolls without a bump")
{
	const Entity land = Show("Land", vec3(0), MakeGrid(160, 0.25f, Hills));
	Content.Add(land, s_Triangles);
	const Entity ball = MakeBody("Ball", {-15, Hills(-15, 0) + 0.52f, 0}, s_Ball,
		{.Damping = 0, .AngularDamping = 0, .Velocity = {6, 0, 0}, .AngularVelocity = {0, 0, glm::degrees(-12.0f)}});
	Step(5);
	float jolt = 0, highest = 0;
	vec3 before = BodyOf(ball).Velocity;
	for (int i = 0; i < 240; i++)
	{
		Step();
		const vec3 now = BodyOf(ball).Velocity;
		jolt = std::max(jolt, glm::distance(now, before));
		before = now;
		const vec3 at = At(ball);
		highest = std::max(highest, at.y - Hills(at.x, at.z));
	}
	// At this speed the hills themselves ask for no more than 11 m/s² of it, beside gravity: 0.35 m/s in a step.
	CHECK_LT(jolt, 0.4f);
	CHECK_LT(highest, 0.56f); // It has never left the ground.
	CHECK_GT(At(ball).x, 3);
}

TEST_CASE_FIXTURE(Meshed, "A figure walks over a landscape and up stairs of triangles, and stops at their walls")
{
	const Entity land = Show("Land", vec3(0), MakeGrid(160, 0.25f, Hills));
	Content.Add(land, s_Triangles);
	const Entity figure = MakeFigure({-10, Hills(-10, 0) + 0.85f, 0});
	Step(30);
	for (int i = 0; i < 300; i++)
	{
		Walk(figure, 3, 1);
		CHECK(Of(figure).IsOnGround);
		CHECK_FALSE(Of(figure).IsAtWall);
	}
	CHECK_EQ(At(figure).x, doctest::Approx(5).epsilon(0.03));

	const Entity stairs = Content.Create("Stairs");
	Content.Add(stairs, Transform{vec3(0, 20, 0)});
	Content.Add(stairs, s_Triangles);
	Show("Ground", vec3(0), MakeBox({-10, -1, -3}, {10, 0, 3}), stairs);
	for (int i = 0; i < 5; i++)
		Show("Step", vec3(0), MakeBox({2 + i * 0.5f, 0, -3}, {5, 0.2f * (i + 1), 3}), stairs);
	Show("Wall", vec3(0), MakeBox({4.9f, 0, -3}, {5, 5, 3}), stairs);
	const Entity climber = MakeFigure({-1, 20.85f, 0});
	Step(10);
	Walk(climber, 3, 200);
	CHECK_EQ(At(climber).x, doctest::Approx(4.6).epsilon(0.01));
	CHECK_EQ(At(climber).y, doctest::Approx(21.8).epsilon(0.002));
	CHECK(Of(climber).IsAtWall);
}

TEST_CASE_FIXTURE(Meshed, "Platforms, layers and parts of a body work with meshes as with everything")
{
	Layers = {{"Ghosts", {"Walls"}}, {"Walls", {}}};
	Collider platform{.Shape = ColliderShape::Mesh, .IsOneWay = true};
	const Entity plank = Show("Plank", {0, 2, 0}, MakeBox({-2, -0.1f, -2}, {2, 0.1f, 2}));
	Content.Add(plank, platform);
	const Entity from = MakeBody("From above", {-1, 4, 0}, s_Ball), below = MakeBody("From below", {1, 0, 0}, s_Ball);
	BodyOf(below).Velocity.y = 9;
	const Entity wall = Show("Wall", {20, 0, 0}, MakeBox({-2, -1, -2}, {2, 0, 2}));
	Content.Add(wall, Collider{.Shape = ColliderShape::Mesh, .Layer = "Walls"});
	const Entity ghost = MakeBody("Ghost", {20, 2, 0}, {.Shape = ColliderShape::Sphere, .Layer = "Ghosts"});
	const Entity other = MakeBody("Other", {21, 2, 0}, {.Shape = ColliderShape::Sphere, .Radius = 0.3f});
	Step(40);
	CHECK_GT(At(below).y, 2.6f);
	Step(200);
	CHECK_EQ(At(from).y, doctest::Approx(2.6).epsilon(0.02));
	CHECK_EQ(At(below).y, doctest::Approx(2.6).epsilon(0.02));
	CHECK_LT(At(ghost).y, -5);
	CHECK_EQ(At(other).y, doctest::Approx(0.3).epsilon(0.05));

	// Two hulls that share everything are told apart, and so are the two parts of one body.
	const Entity barbell = MakeBody("Barbell", {40, 3, 0}, {.Size = {2, 0.1f, 0.1f}});
	const Entity left = Show("Left", {-1, 0, 0}, BuiltInMesh("Sphere"), barbell);
	const Entity right = Show("Right", {1, 0, 0}, BuiltInMesh("Sphere"), barbell);
	Content.Add(left, s_Hull);
	Content.Add(right, Collider{.Shape = ColliderShape::Convex, .IsTrigger = true});
	Step();
	CHECK_EQ(Get().CastRay({39, 10, 0}, {0, -1, 0}, 20)->Part, left);
	CHECK_FALSE(Get().CastRay({41.2f, 10, 0}, {0, -1, 0}, 20));
	CHECK_EQ(Get().CastRay({41.2f, 10, 0}, {0, -1, 0}, 20, {.SeesTriggers = true})->Part, right);
	Step(20); // Nothing of the trigger weighs anything, so it tips to the other side.
	CHECK_LT(std::abs(BodyOf(barbell).AngularVelocity.z), 1);
}

TEST_CASE_FIXTURE(Meshed, "In a flat scene meshes are solid as one sees them from the front")
{
	MakeFlat();
	const Entity ground = Show("Ground", {0, 0, 5}, MakeBox({-10, -1, -2}, {10, 0, 2}));
	Content.Add(ground, s_Triangles);
	const Entity house = Show("House", {4, 0, 0}, MakeBox({-1, 0, -3}, {1, 2, 3}));
	Content.Add(house, s_Triangles);
	// Turned around Y by a quarter: 6 m wide from the front.
	const Entity barn = Show("Barn", {-6, 0, 0}, MakeBox({-1, 0, -3}, {1, 2, 3}));
	Content.TryGet<Transform>(barn)->Rotation = glm::angleAxis(glm::radians(90.0f), vec3(0, 1, 0));
	Content.Add(barn, s_Triangles);
	const Entity crate = Show("Crate", {0, 3, -4}, BuiltInMesh("Cube"));
	Content.TryGet<Transform>(crate)->Rotation = glm::angleAxis(glm::radians(90.0f), vec3(1, 0, 0));
	Content.Add(crate, s_Hull);
	Content.Add(crate, Body());
	const Entity ball = MakeBody("Ball", {-8, 5, 1}, s_Ball);
	const Entity sphere = Show("Sphere", {4, 5, 2}, BuiltInMesh("Sphere"));
	Content.Add(sphere, s_Hull);
	Content.Add(sphere, Body{.AngularDamping = 5});
	Step(300);
	CHECK_EQ(At(crate).y, doctest::Approx(0.5).epsilon(0.02));
	CHECK_EQ(At(crate).z, -4);
	CHECK_EQ(At(ball).y, doctest::Approx(2.5).epsilon(0.02));
	CHECK_EQ(At(sphere).y, doctest::Approx(2.5).epsilon(0.02));
	CHECK_EQ(MeasureOf(crate)->Shape, ColliderShape::Polygon);
	CHECK_EQ(MeasureOf(crate)->Points.size(), 4);
	CHECK_EQ(MeasureOf(house)->Meshes[0].Solid->Edges.size(), 4);
	CHECK_EQ(MeasureOf(barn)->Half.x, doctest::Approx(3));

	const Entity sheet = Show("Sheet", vec3(0, 20, 0), BuiltInMesh("Plane"));
	Content.Add(sheet, s_Triangles);
	CHECK_EQ(FailureOf(sheet),
		"its mesh has no area when it is seen from the front, as everything in a flat scene is. Take a Box");
	Content.TryGet<Collider>(sheet)->Shape = ColliderShape::Convex;
	CHECK_EQ(
		FailureOf(sheet), "its mesh is flat, and there is no hull around what has no thickness. Take a Mesh or a Box");

	// What rolls about is made once.
	const size_t made = Kept().CountMade();
	BodyOf(crate).AngularVelocity.z = 200;
	for (int i = 0; i < 20; i++)
	{
		BodyOf(crate).Mass += 1; // Makes it anew.
		Step(2);
	}
	CHECK_LE(Kept().CountMade(), made + 1);
}

TEST_CASE("Meshes make the same game the same to the last bit, whether they were kept or not")
{
	const auto play = [](AssetDatabase* kept)
	{
		Meshed game;
		if (kept)
			game.Physics = std::make_unique<PhysicsWorld>(game.Content, *kept, game.Layers);
		game.Content.Add(game.Show("Land", vec3(0), MakeGrid(30, 0.5f, Hills)), s_Triangles);
		std::vector<Entity> bodies;
		const char* shapes[] = {"Cube", "Sphere", "Cone", "Cylinder"};
		for (int i = 0; i < 24; i++)
		{
			const Entity body = game.Show("Body", {i % 6 - 3, 2 + i / 6 * 1.2f, i % 5}, BuiltInMesh(shapes[i % 4]));
			game.Content.TryGet<Transform>(body)->Scale = {1, 1 + i % 3 * 0.2f, 1};
			game.Content.Add(body, s_Hull);
			game.Content.Add(body, Body{.Mass = 1.0f + i});
			bodies.push_back(body);
		}
		std::vector<float> places;
		for (int i = 0; i < 90; i++)
		{
			game.Step();
			for (const Entity body : bodies)
				places.insert(places.end(), {game.At(body).x, game.At(body).y, game.At(body).z});
		}
		return places;
	};
	AssetDatabase assets;
	const std::vector<float> first = play(nullptr);
	CHECK(first == play(nullptr));
	CHECK(first == play(&assets));
	CHECK(first == play(&assets));
}

// Measured by hand: TestStarter UnitTests --test-case="What * cost*" --no-skip
TEST_CASE("What solid meshes cost" * doctest::skip())
{
	Meshed game;
	const Entity land = game.Show("Land", vec3(0), MakeGrid(1000, 1, [](float x, float z) { return 5 * Hills(x, z); }));
	game.Content.Add(land, s_Triangles);
	Measure("A level of 2,000,000 triangles, for the first time", 1, [&] { game.Get(); });
	const auto beginAgain = [&]
	{
		game.Physics.reset();
		game.Get();
	};
	Measure("to begin again beside it", 20, beginAgain);
	for (int i = 0; i < 1000; i++)
		game.MakeBody("Ball", {i % 40 * 3 - 60, 6, i / 40 * 3 - 40}, s_Ball);
	const Entity figure = game.MakeFigure({0, 7, 100});
	Measure("1000 balls that roll on it and a figure, a step", 240, [&] { game.Walk(figure, 3, 1); });
	Measure("a ray from above", 1000, [&] { CHECK(game.Get().CastRay({3, 50, 100}, {0, -1, 0}, 100)); });

	Meshed crates;
	crates.MakeFloor();
	const auto make = [&](AssetId mesh, const Collider& collider)
	{
		for (int i = 0; i < 1000; i++)
		{
			const Entity crate = crates.Show("Crate", {i % 10 * 1.2f, 1 + i / 100 * 1.1f, i / 10 % 10 * 1.2f}, mesh);
			crates.Content.Add(crate, collider);
			crates.Content.Add(crate, Body());
		}
	};
	make(BuiltInMesh("Cylinder"), s_Hull);
	Measure("1000 equal hulls, for the first time", 1, [&] { crates.Get(); });
	CHECK_EQ(crates.Kept().CountMade(), 1);
	Measure("1000 of them that fall on a heap, a step", 180, [&] { crates.Step(); });
}

TEST_SUITE_END();
