// The thinking behind the canvas of the Interface page. What the mouse makes of it is in TestInterfacePage.cpp.
#include "Editor/GameInterface/BoxTools.h"
#include "Editor/SessionFixture.h"
#include "Engine/Interface/InterfaceComponents.h"

#include <doctest/doctest.h>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct ToolFixture : SessionFixture
{
	ToolFixture() { Top = Make(Entity::None, "Canvas", Canvas{.Size = {400, 300}}); }
	template <class T>
	Entity Make(Entity parent, const char* name, const T& component)
	{
		World& world = Content();
		const Entity entity = world.Create(name, parent);
		world.Add(entity, component);
		return entity;
	}
	Entity Area(Entity parent, const char* name, vec2 low, vec2 size, bool isSeen = true)
	{
		const Entity entity = Make(parent, name, Box{.Position = low, .Size = size});
		if (isSeen)
			Content().Add(entity, Picture());
		return entity;
	}
	World& Content() { return const_cast<World&>(Editor->Scene()); } // Without the history: nothing here is undone.
	InterfaceMap Map() { return {Editor->Scene(), Editor->Assets().Kept<TextBook>()}; }
	std::string Names(const std::vector<Entity>& entities)
	{
		std::string names;
		for (const Entity entity : entities)
			names += (names.empty() ? "" : " ") + Editor->Scene().NameOf(entity);
		return names;
	}

	Entity Top = Entity::None;
};

void CheckNear(vec2 a, vec2 b)
{
	CHECK_EQ(a.x, doctest::Approx(b.x).epsilon(0.0001));
	CHECK_EQ(a.y, doctest::Approx(b.y).epsilon(0.0001));
}

} // namespace

TEST_SUITE_BEGIN("BoxTools");

TEST_CASE("A handle moves its sides, and the others stay")
{
	const BoxSpot box{{100, 50}, {80, 40}};
	BoxSpot now = PulledFrame(box, {.Side = {1, 1}, .By = {10, 20}});
	CHECK_EQ(now.Low, vec2(100, 50));
	CHECK_EQ(now.Size, vec2(90, 60));
	now = PulledFrame(box, {.Side = {-1, 0}, .By = {10, 20}});
	CHECK_EQ(now.Low, vec2(110, 50));
	CHECK_EQ(now.Size, vec2(70, 40));
	now = PulledFrame(box, {.Side = {1, 1}, .By = {40, 5}, .KeepsShape = true});
	CHECK_EQ(now.Size, vec2(120, 60));
	now = PulledFrame(box, {.Side = {0, 1}, .By = {0, 40}, .KeepsShape = true}); // From the middle of that side.
	CHECK_EQ(now.Size, vec2(160, 80));
	CHECK_EQ(now.Low, vec2(60, 50));
	now = PulledFrame({{40, 60}, {100, 60}}, {.Side = {-1, -1}, .By = {-7, 0}, .KeepsShape = true, .IsWhole = true});
	CHECK_EQ(now.Size, vec2(107, 64));
	CHECK_EQ(now.Low + now.Size, vec2(140, 120)); // The other corner is where it was.
	now = PulledFrame(box, {.Side = {1, 0}, .By = {10, 0}, .IsFromMiddle = true});
	CHECK_EQ(now.Low, vec2(90, 50));
	CHECK_EQ(now.Size, vec2(100, 40));
	now = PulledFrame(box, {.Side = {1, 0}, .By = {-500, 0}}); // Nothing is turned inside out.
	CHECK_EQ(now.Low, vec2(100, 50));
	CHECK_EQ(now.Size, vec2(1, 40));
}

TEST_CASE_FIXTURE(ToolFixture, "The corner across from a handle stays where it is, also of a Box that is turned")
{
	for (const float turn : {0.0f, 30.0f, -100.0f})
		for (const vec2 pivot : {vec2(0.5f), vec2(0, 1)})
		{
			const Entity frame = Make(Top, "Frame", Box{.Position = {50, 40}, .Size = {200, 200}, .Turn = 15});
			const Entity box =
				Make(frame, "Box", Box{.Position = {40, 60}, .Size = {80, 50}, .Turn = turn, .Pivot = pivot});
			const InterfaceMap before = Map();
			const FlatPlace place = before.Find(box)->Place;
			const vec2 still = place(vec2(0, 50)), handle = place(vec2(80, 0)); // Pulled at the upper right corner.
			const BoxSpot now = Pulled(PulledFrom(Editor->Scene(), before, box), {.Side = {1, -1}, .By = {25, -10}});
			*Content().TryGet<Box>(box) = before.PutTo(box, now);
			const InterfaceMap after = Map();
			const BoxPlace& moved = *after.Find(box);
			CheckNear(moved.Place(vec2(0, moved.Size.y)), still);
			CheckNear(moved.Place(vec2(moved.Size.x, 0)), handle + vec2(25, -10));
			Content().Destroy(frame);
		}
}

TEST_CASE("Several are pulled by the frame around them")
{
	const BoxSpot around{{100, 100}, {200, 100}}, now{{100, 100}, {400, 100}};
	const BoxSpot spot = Pulled({{250, 150}, {50, 50}}, around, now);
	CHECK_EQ(spot.Low, vec2(400, 150));
	CHECK_EQ(spot.Size, vec2(100, 50));
}

TEST_CASE("Edges and middles are what one stops at")
{
	BoxGuides guides;
	guides.Add({{100, 100}, {60, 40}});
	CHECK_EQ(guides.Snap({{97, 200}, {20, 20}}, {}, 5), vec2(3, 0));
	CHECK_EQ(guides.Snap({{84, 200}, {10, 20}}, {}, 5), vec2(0));         // Too far,
	CHECK_EQ(guides.Snap({{119, 200}, {20, 20}}, {}, 5), vec2(1, 0));     // and by its middle.
	CHECK_EQ(guides.Snap({{98, 200}, {59, 20}}, {}, 5), vec2(2, 0));      // The closest counts.
	CHECK_EQ(guides.Snap({{98, 137}, {59, 20}}, {1, 1}, 5), vec2(3, 0));  // Only what is pulled:
	CHECK_EQ(guides.Snap({{98, 137}, {59, 20}}, {0, -1}, 5), vec2(0, 3)); // here the upper edge.

	const std::vector<BoxGuide> lines = guides.Touched({{100, 200}, {20, 20}}, {});
	REQUIRE_EQ(lines.size(), 1u);
	CHECK_EQ(lines[0].Axis, 0);
	CHECK_EQ(lines[0].At, 100);
	CHECK_EQ(lines[0].From, 100); // From the one to the end of the other.
	CHECK_EQ(lines[0].To, 220);
}

TEST_CASE("Where nothing is near one stops on the grid")
{
	BoxGuides guides;
	guides.Add({{100, 100}, {60, 40}});
	guides.SetGrid(8);
	CHECK_EQ(guides.Snap({{97, 200}, {20, 20}}, {}, 5), vec2(3, 0));     // The edge at 100 comes first.
	CHECK_EQ(guides.Snap({{51, 205}, {10, 20}}, {}, 5), vec2(-3, 3));    // The upper left corner goes to its lines,
	CHECK_EQ(guides.Snap({{51, 205}, {10, 20}}, {1, 0}, 5), vec2(3, 0)); // or the edge that is pulled.
	CHECK_EQ(guides.Snap({{51, 205}, {10, 20}}, {-1, 1}, 5), vec2(-3, -1));
	CHECK_EQ(guides.Snap({{-13, -11}, {4, 4}}, {}, 5), vec2(-3, 3));
	CHECK(guides.Touched({{48, 208}, {10, 20}}, {}).empty()); // It is everywhere, so no line is drawn for it.
	guides.Clear();
	CHECK_EQ(guides.Snap({{51, 205}, {10, 20}}, {}, 5), vec2(0));
}

TEST_CASE_FIXTURE(ToolFixture, "What a click takes")
{
	const Entity veil = Area(Top, "Veil", {0, 0}, {400, 300}, false), frame = Area(veil, "Frame", {20, 20}, {200, 200}),
				 item = Area(frame, "Item", {10, 10}, {100, 100}), deep = Area(item, "Deep", {10, 10}, {50, 50}),
				 side = Area(frame, "Side", {120, 10}, {50, 50});
	const InterfaceMap map = Map();
	const InterfaceMap::Sheet& sheet = map.Sheets()[0];
	const std::vector<Entity> at = BoxesAt(sheet, {50, 50});
	CHECK_EQ(Names(at), "Veil Frame Item Deep");
	CHECK_EQ(Names(BoxesAt(sheet, {380, 280})), ""); // The one that reaches over everything is not to be seen there.

	const World& world = Editor->Scene();
	const auto taken = [&](std::vector<Entity> selected) { return world.NameOf(TakenOf(world, at, selected)); };
	CHECK_EQ(taken({}), "Veil");
	CHECK_EQ(taken({frame}), "Frame");
	CHECK_EQ(taken({side}), "Item"); // What lies beside something selected,
	CHECK_EQ(taken({deep}), "Deep");
	CHECK_EQ(taken({item}), "Item");
	static_cast<void>(veil);
}

TEST_CASE_FIXTURE(ToolFixture, "What something new goes into")
{
	const Entity veil = Area(Top, "Veil", {0, 0}, {400, 300}, false), frame = Area(veil, "Frame", {20, 20}, {200, 200}),
				 text = Make(frame, "Text", Box{.Position = {10, 10}, .Size = {100, 30}});
	Content().Add(text, Label());
	const World& world = Editor->Scene();
	const InterfaceMap map = Map();
	const InterfaceMap::Sheet& sheet = map.Sheets()[0];
	CHECK_EQ(HolderAt(world, sheet, {40, 40}, {}, false), frame); // A text holds nothing.
	CHECK_EQ(HolderAt(world, sheet, {300, 280}, {}, false), Entity::None);
	CHECK_EQ(HolderAt(world, sheet, {300, 280}, std::array{frame}, false), veil); // One works in there just now.
	CHECK_EQ(HolderAt(world, sheet, {40, 40}, std::array{frame}, true), veil);    // Not into itself.
}

TEST_CASE_FIXTURE(ToolFixture, "Where something goes in a row and in a grid")
{
	const Entity row = Make(Top, "Row", Box{.Position = {10, 10}, .Size = {130, 200}});
	Content().Add(row, Stack{.Direction = StackDirection::Row, .Gap = 10, .PerLine = 3});
	std::vector<Entity> made;
	for (int i = 0; i < 5; i++) // At 10, 50 and 90, in two lines.
		made.push_back(Area(row, "Cell", {0, 0}, {30, 30}));
	const World& world = Editor->Scene();
	const InterfaceMap map = Map();
	const auto slot = [&](vec2 point, std::vector<Entity> moved = {}) { return SlotIn(world, map, row, point, moved); };
	CHECK_EQ(map.Find(made[4])->Place.At, vec2(50, 50));
	CHECK_EQ(slot({12, 20}).Index, 0);
	CHECK_EQ(slot({30, 20}).Index, 1);
	CHECK_EQ(slot({30, 20}).From, vec2(45, 10)); // Between the two.
	CHECK_EQ(slot({30, 20}).To, vec2(45, 40));
	CHECK_EQ(slot({130, 20}).Index, 3); // At the end of the first line,
	CHECK_EQ(slot({12, 60}).Index, 3);  // or at the beginning of the second.
	CHECK_EQ(slot({130, 60}).Index, 5);
	CHECK_EQ(slot({130, 60}, {made[0]}).Index, 4);                // What is moved does not count itself.
	CHECK_EQ(OutOfStack(world, map, made[1], {52, 20}, {}), row); // Near its edge,
	CHECK_EQ(OutOfStack(world, map, made[1], {65, 20}, {}), made[1]);
	CHECK_EQ(OutOfStack(world, map, made[1], {65, 20}, std::array{made[0]}), row); // or from the same row.
}

TEST_CASE_FIXTURE(ToolFixture, "What is not shown yet is seen while one works on it")
{
	const Entity frame = Area(Top, "Frame", {20, 20}, {200, 200}), item = Area(frame, "Item", {10, 10}, {100, 100});
	Content().TryGet<Box>(frame)->IsShown = false;
	const World& world = Editor->Scene();
	InterfaceMap map = Map();
	InterfaceLayout& layout = map.Sheets()[0].Layout;
	ShowForWork(layout, world, {}, {});
	CHECK_FALSE(map.Find(item)->IsShown);
	ShowForWork(layout, world, {}, std::array{item});
	CHECK(map.Find(frame)->IsShown);
	CHECK(map.Find(item)->IsShown);
	ShowForWork(layout, world, {world.IdOf(frame)}, std::array{item}); // Hidden in the Outliner is hidden.
	CHECK_FALSE(map.Find(item)->IsShown);
}
