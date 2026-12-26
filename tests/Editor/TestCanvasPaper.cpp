// Which entities belong to the interface of a game, and where its Canvases lie on the paper.
#include "Editor/GameInterface/CanvasPaper.h"
#include "Engine/Game/EngineTypes.h"
#include "Engine/World/Transform.h"

#include <doctest/doctest.h>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct PaperFixture
{
	PaperFixture()
		: Scene(Registry)
	{
		AddEngineComponents(Registry);
	}
	Entity AddCanvas(const char* name, vec2 size, Entity parent = Entity::None)
	{
		const Entity entity = Scene.Create(name, parent);
		Scene.Add<Canvas>(entity, {.Size = size});
		return entity;
	}
	Entity AddPlaced(const char* name, vec2 size, vec2 place, Entity parent = Entity::None)
	{
		const Entity entity = Scene.Create(name, parent);
		Scene.Add<Canvas>(entity, {.Size = size, .Place = place, .IsPlaced = true});
		return entity;
	}
	vec2 CornerOf(Entity entity) const
	{
		for (const CanvasSpot& spot : SpotsOnPaper(Scene))
			if (spot.Top == entity)
				return spot.Corner;
		FAIL("It is not on the paper");
		return {};
	}

	ComponentRegistry Registry;
	World Scene;
};

} // namespace

TEST_SUITE_BEGIN("CanvasPaper");

TEST_CASE_FIXTURE(PaperFixture, "What belongs to the interface, and what to the world")
{
	const Entity lamp = Scene.Create("Lamp"), hud = AddCanvas("Hud", {100, 100}), life = Scene.Create("Life", hud),
				 name = Scene.Create("Name", life);
	Scene.Add<Box>(life);
	const Entity folder = Scene.Create("Folder"), menu = AddCanvas("Menu", {100, 100}, folder);
	Scene.Add<CanvasFolder>(folder);
	const Entity empty = Scene.Create("Empty folder");
	Scene.Add<CanvasFolder>(empty);
	// Something in the world with a sign that belongs to the screen.
	const Entity door = Scene.Create("Door"), knob = Scene.Create("Knob", door),
				 sign = AddCanvas("Sign", {100, 100}, door);
	const Entity bar = Scene.Create("Bar"); // As in a prefab of one Box.
	Scene.Add<Box>(bar);

	const InterfaceParts parts(Scene);
	for (const Entity entity : {hud, life, name, folder, menu, empty, sign, bar})
	{
		CAPTURE(Scene.NameOf(entity));
		CHECK(parts.Contains(entity));
	}
	for (const Entity entity : {lamp, door, knob, Entity::None})
		CHECK_FALSE(parts.Contains(entity));
	CHECK_EQ(parts.Tops(), std::vector{hud, folder, empty, sign, bar});
	CHECK_EQ(parts.Canvases(), 3);
	CHECK(parts.IsFolder(folder));
	CHECK_FALSE(parts.IsFolder(hud));
	CHECK_EQ(parts.FolderOf(menu), folder);
	CHECK_EQ(parts.FolderOf(hud), Entity::None);
}

TEST_CASE_FIXTURE(PaperFixture, "A group that holds nothing but Canvases is a folder too")
{
	const Entity group = Scene.Create("Group");
	AddCanvas("A", {100, 100}, group);
	CHECK(InterfaceParts(Scene).IsFolder(group));
	const Entity other = Scene.Create("Lamp", group);
	CHECK_FALSE(InterfaceParts(Scene).IsFolder(group));
	CHECK_FALSE(InterfaceParts(Scene).Contains(group));
	Scene.Destroy(other);
	Scene.Add<Transform>(group);
	CHECK_FALSE(InterfaceParts(Scene).IsFolder(group));
}

TEST_CASE_FIXTURE(PaperFixture, "Canvases that nobody placed stand in a row, right of those that have a place")
{
	const Entity a = AddCanvas("A", {400, 200}), b = AddCanvas("B", {100, 100});
	CHECK_EQ(CornerOf(a), vec2(0));
	CHECK_EQ(CornerOf(b), vec2(400 + GapFor({400, 200}), 0));
	const Entity placed = AddPlaced("Placed", {300, 100}, {1000, 50});
	CHECK_EQ(CornerOf(placed), vec2(1000, 50));
	CHECK_EQ(CornerOf(a), vec2(1300 + GapFor({300, 100}), 50));
	CHECK(CornerOf(b).x > CornerOf(a).x + 400);

	// A copy lies right on what it was made of, until it gets a place of its own.
	const Entity copy = AddPlaced("Copy", {300, 100}, {1000, 50});
	CHECK_EQ(CornerOf(placed), vec2(1000, 50));
	CHECK(CornerOf(copy).x > 1300);
}

TEST_CASE_FIXTURE(PaperFixture, "A free place is beside those in the folder, and on none of the others")
{
	const vec2 size(100, 100);
	CHECK_EQ(FreeSpot(Scene, size, Entity::None), vec2(0));
	const Entity folder = Scene.Create("Folder");
	Scene.Add<CanvasFolder>(folder);
	AddPlaced("A", size, {0, 0}, folder);
	AddPlaced("Far", size, {2000, 300});
	const float gap = GapFor(size);
	CHECK_EQ(FreeSpot(Scene, size, folder), vec2(100 + gap, 0));
	CHECK_EQ(FreeSpot(Scene, size, Entity::None), vec2(2100 + gap, 0));
	AddPlaced("In the way", size, {150, 20});
	CHECK_EQ(FreeSpot(Scene, size, folder), vec2(250 + gap, 0));
}

TEST_SUITE_END();
