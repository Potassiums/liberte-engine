#include "Editor/View/Gizmo.h"

#include <doctest/doctest.h>

using namespace Engine;
using namespace Engine::Editor;

TEST_SUITE_BEGIN("Gizmo");

namespace
{

constexpr float Length = 108;

void CheckNear(vec3 found, vec3 wanted, float most = 1e-3f)
{
	INFO(found.x, " ", found.y, " ", found.z, " instead of ", wanted.x, " ", wanted.y, " ", wanted.z);
	CHECK_LT(glm::distance(found, wanted), most);
}

struct GizmoFixture
{
	GizmoFixture() { LookFrom({3, 4, 6}); }

	void LookFrom(vec3 from, bool isOrthographic = false)
	{
		ViewCamera view;
		view.LookAt(from, {0, 0, 0});
		view.IsOrthographic = isOrthographic;
		Picture = {view.Eye({}), {1200, 800}};
	}
	GizmoStand Stand(GizmoTool tool, GizmoAxes axes = GizmoAxes::Global, GizmoPivot pivot = GizmoPivot::Median)
	{
		const GizmoPlace place = PlaceGizmo(Things, {}, tool, axes, pivot, Cursor, Picture.Eye.Rotation);
		const std::optional<GizmoStand> stand = GizmoStand::Of(tool, place, Picture, Length);
		REQUIRE(stand);
		return *stand;
	}
	vec2 Point(vec3 place) const { return *Picture.PointOf(place); }
	// Pulls it from where one place of the world is seen to where the other is.
	GizmoDrag Pull(const GizmoStand& stand, GizmoPart part, vec3 from, vec3 to, GizmoDrag::Hand hand = {})
	{
		std::optional<GizmoDrag> drag = GizmoDrag::Begin(stand, part, Picture, Point(from), Things);
		REQUIRE(drag);
		CHECK(drag->Pull(Picture, {Point(from)}, {}));
		CHECK_LT(glm::length(drag->Change().Move), 1e-3f); // Taking it moves nothing.
		CHECK_LT(std::abs(drag->Change().Turn), 1e-2f);
		CHECK_LT(glm::distance(drag->Change().Scale, vec3(1)), 1e-3f);
		hand.Pointer = Point(to);
		CHECK(drag->Pull(Picture, hand, Snapping));
		return *drag;
	}

	ViewPicture Picture;
	std::vector<GizmoThing> Things{{.Id = {1}, .Place = {}}};
	Placement Cursor{.Position = {1, 0, 1}, .Rotation = FromEulerDegrees({0, 45, 0})};
	GizmoSnapping Snapping;
};

} // namespace

TEST_CASE_FIXTURE(GizmoFixture, "Each handle is under the pointer where it is seen")
{
	for (const bool isOrthographic : {false, true})
	{
		LookFrom({3, 4, 6}, isOrthographic);
		const GizmoStand move = Stand(GizmoTool::Move);
		const float size = move.Size;
		CHECK_EQ(glm::distance(Point({0, 0, 0}), Point(Picture.Eye.Rotation * vec3(size, 0, 0))),
			doctest::Approx(Length).epsilon(0.01));
		const auto at = [&](const GizmoStand& stand, vec3 place) { return stand.PartAt(Picture, Point(place), 1); };
		CHECK_EQ(at(move, vec3(size * 0.7f, 0, 0)), GizmoPart::X);
		CHECK_EQ(at(move, vec3(0, size * 0.7f, 0)), GizmoPart::Y);
		CHECK_EQ(at(move, vec3(0, 0, size * 0.7f)), GizmoPart::Z);
		const float middle = size * (GizmoStand::SquareFrom + GizmoStand::SquareTo) / 2;
		CHECK_EQ(at(move, vec3(0, middle, middle)), GizmoPart::YZ);
		CHECK_EQ(at(move, vec3(middle, 0, middle)), GizmoPart::XZ);
		CHECK_EQ(at(move, vec3(middle, middle, 0)), GizmoPart::XY);
		CHECK_EQ(at(move, vec3(0)), GizmoPart::All);
		CHECK_EQ(at(move, vec3(-size, 0, 0)), GizmoPart::None);

		const GizmoStand scale = Stand(GizmoTool::Scale);
		CHECK_EQ(at(scale, vec3(0, middle, middle)), GizmoPart::None); // It has no squares.
		CHECK_EQ(at(scale, vec3(0, size * 0.9f, 0)), GizmoPart::Y);

		const GizmoStand turn = Stand(GizmoTool::Rotate);
		const float ring = size * GizmoStand::Ring;
		CHECK_EQ(at(turn, glm::normalize(vec3(0, 1, 2)) * ring), GizmoPart::X);
		CHECK_EQ(at(turn, glm::normalize(vec3(1, 0, 2)) * ring), GizmoPart::Y);
		CHECK_EQ(at(turn, glm::normalize(vec3(2, 1, 0)) * ring), GizmoPart::Z);
		CHECK_EQ(at(turn, vec3(0)), GizmoPart::None);
		CHECK_EQ(at(turn, glm::normalize(vec3(-1, 0, -2)) * ring), GizmoPart::None); // Behind.
	}
}

TEST_CASE_FIXTURE(GizmoFixture, "What points at the eye cannot be pulled, and nothing behind it")
{
	LookFrom({0, 0, 8});
	const GizmoStand stand = Stand(GizmoTool::Move);
	CHECK_EQ(stand.Shown[static_cast<size_t>(GizmoPart::Z)], 0);
	CHECK_EQ(stand.Shown[static_cast<size_t>(GizmoPart::X)], 1);
	CHECK_EQ(stand.Shown[static_cast<size_t>(GizmoPart::YZ)], 0); // Seen from its edge.
	CHECK_EQ(stand.Shown[static_cast<size_t>(GizmoPart::XY)], 1);
	GizmoPlace behind;
	behind.At = {0, 0, 20};
	CHECK_FALSE(GizmoStand::Of(GizmoTool::Move, behind, Picture, Length));
	CHECK_FALSE(GizmoStand::Of(GizmoTool::Select, stand.Place, Picture, Length));
}

TEST_CASE_FIXTURE(GizmoFixture, "What is pulled stays under the pointer")
{
	Things = {{.Id = {1}, .Place = {.Position = {1, 0.5f, -1}, .Rotation = FromEulerDegrees({20, 30, 40})}}};
	for (const GizmoAxes axes : {GizmoAxes::Global, GizmoAxes::Local, GizmoAxes::View, GizmoAxes::Cursor})
	{
		const GizmoStand stand = Stand(GizmoTool::Move, axes);
		const vec3 at = stand.Place.At;
		const std::array<vec3, 3>& along = stand.Place.Axes;
		for (int axis = 0; axis < 3; axis++)
		{
			const vec3 way = along[static_cast<size_t>(axis)];
			if (stand.Shown[static_cast<size_t>(axis) + 1] < 0.5f)
				continue;
			const auto part = static_cast<GizmoPart>(axis + 1);
			const vec3 grabbed = at + way * stand.Size * 0.6f;
			const GizmoDrag drag = Pull(stand, part, grabbed, grabbed + way * 1.7f);
			CheckNear(drag.Things()[0].Place.Position, at + way * 1.7f);
			CheckNear(drag.Place().At, at + way * 1.7f);
			CHECK_EQ(drag.Things()[0].Place.Rotation, Things[0].Place.Rotation);
		}
		const vec3 inPlane = along[0] * 0.8f - along[1] * 0.4f;
		if (stand.Shown[static_cast<size_t>(GizmoPart::XY)] > 0.5f)
			CheckNear(Pull(stand, GizmoPart::XY, at, at + inPlane).Things()[0].Place.Position, at + inPlane);
		const vec3 across = Picture.Eye.Rotation * vec3(0.7f, -0.3f, 0);
		CheckNear(Pull(stand, GizmoPart::All, at, at + across).Things()[0].Place.Position, at + across);
	}
	// Above the horizon the pointer is on no place of the floor.
	const GizmoStand stand = Stand(GizmoTool::Move);
	std::optional<GizmoDrag> drag = GizmoDrag::Begin(stand, GizmoPart::XZ, Picture, Point(stand.Place.At), Things);
	REQUIRE(drag);
	CHECK(drag->Pull(Picture, {Point(stand.Place.At + vec3(1, 0, 0))}, {}));
	const GizmoChange before = drag->Change();
	CHECK_FALSE(drag->Pull(Picture, {vec2(600, -5000)}, {}));
	CHECK_EQ(drag->Change().Move, before.Move);
}

TEST_CASE_FIXTURE(GizmoFixture, "Rings turn as far as the pointer goes around, more than once if need be")
{
	const GizmoStand stand = Stand(GizmoTool::Rotate);
	const float ring = stand.Size * GizmoStand::Ring;
	const auto around = [&](float degrees)
	{ return vec3(std::sin(glm::radians(degrees)), 0, std::cos(glm::radians(degrees))) * ring; };
	std::optional<GizmoDrag> drag = GizmoDrag::Begin(stand, GizmoPart::Y, Picture, Point(around(10)), Things);
	REQUIRE(drag);
	for (int degrees = 10; degrees <= 410; degrees += 20)
		CHECK(drag->Pull(Picture, {Point(around(static_cast<float>(degrees)))}, {}));
	CHECK_EQ(drag->Change().Turn, doctest::Approx(400).epsilon(0.001));
	CheckNear(ToEulerDegrees(drag->Things()[0].Place.Rotation), {0, 40, 0}, 0.1f);
	CHECK_FALSE(drag->Pull(Picture, {Point(vec3(0))}, {})); // In the middle it has no angle.

	const GizmoDrag steps =
		Pull(stand, GizmoPart::Y, around(10), around(33), {.TurnsSnapping = true}); // 23 degrees in steps of 5.
	CHECK_EQ(steps.Change().Turn, doctest::Approx(25));
	CHECK_EQ(Pull(stand, GizmoPart::Y, around(10), around(33), {.TurnsSnapping = true, .IsFine = true}).Change().Turn,
		doctest::Approx(23));

	// Seen from its edge a ring turns by the way along it, as if a wheel were pulled.
	LookFrom({0, 0, 8});
	const GizmoStand edge = Stand(GizmoTool::Rotate);
	const float far = edge.Size * GizmoStand::Ring;
	const GizmoDrag wheel = Pull(edge, GizmoPart::Y, {0, 0, far}, {far * 0.5f, 0, 0});
	CHECK_GT(wheel.Change().Turn, 20);
	CHECK_LT(wheel.Change().Turn, 40);
}

TEST_CASE_FIXTURE(GizmoFixture, "Several are turned around the pivot, or each around itself")
{
	Things = {{.Id = {1}, .Place = {.Position = {-1, 0, 0}}}, {.Id = {2}, .Place = {.Position = {3, 0, 0}}}};
	const Bounds bounds{{-2, -1, -1}, {8, 1, 1}};
	const auto at = [&](GizmoPivot pivot)
	{ return PlaceGizmo(Things, bounds, GizmoTool::Rotate, GizmoAxes::Global, pivot, Cursor, Picture.Eye.Rotation); };
	CheckNear(at(GizmoPivot::Median).At, {1, 0, 0});
	CheckNear(at(GizmoPivot::Each).At, {1, 0, 0});
	CheckNear(at(GizmoPivot::Bounds).At, {3, 0, 0});
	CheckNear(at(GizmoPivot::Main).At, {3, 0, 0});
	CheckNear(at(GizmoPivot::Cursor).At, {1, 0, 1});

	const GizmoChange quarter{.Turn = 90, .Axis = 1};
	CheckNear(Apply(quarter, at(GizmoPivot::Median), Things[1].Place).Position, {1, 0, -2});
	CheckNear(Apply(quarter, at(GizmoPivot::Main), Things[0].Place).Position, {3, 0, 4});
	const Placement itself = Apply(quarter, at(GizmoPivot::Each), Things[0].Place);
	CheckNear(itself.Position, {-1, 0, 0});
	CheckNear(ToEulerDegrees(itself.Rotation), {0, 90, 0}, 0.01f);

	const GizmoChange twice{.Scale = {2, 1, 1}};
	CheckNear(Apply(twice, at(GizmoPivot::Median), Things[1].Place).Position, {5, 0, 0});
	CheckNear(Apply(twice, at(GizmoPivot::Each), Things[1].Place).Position, {3, 0, 0});
	CheckNear(Apply(twice, at(GizmoPivot::Each), Things[1].Place).Scale, {2, 1, 1});
}

TEST_CASE_FIXTURE(GizmoFixture, "The axes are the world's, its own, its parent's, or those of its angles")
{
	const quat parent = FromEulerDegrees({0, 90, 0}), turned = FromEulerDegrees({30, 20, 50});
	Things = {{.Id = {1}, .Place = {.Rotation = parent * turned}, .ParentRotation = parent}};
	const auto axes = [&](GizmoAxes kind) { return Stand(GizmoTool::Rotate, kind).Place.Axes; };
	CheckNear(axes(GizmoAxes::Global)[0], {1, 0, 0});
	CheckNear(axes(GizmoAxes::Local)[0], parent * turned * vec3(1, 0, 0));
	CheckNear(axes(GizmoAxes::Parent)[0], {0, 0, -1});
	CheckNear(axes(GizmoAxes::View)[2], Picture.Eye.Rotation * vec3(0, 0, 1));
	CheckNear(axes(GizmoAxes::Cursor)[0], Cursor.Rotation * vec3(1, 0, 0));
	// Turning around one of them changes that angle and no other.
	for (int axis = 0; axis < 3; axis++)
	{
		vec3 wanted(30, 20, 50);
		wanted[axis] += 10;
		const Placement place =
			Apply({.Turn = 10, .Axis = axis}, Stand(GizmoTool::Rotate, GizmoAxes::Gimbal).Place, Things[0].Place);
		CheckNear(ToEulerDegrees(glm::conjugate(parent) * place.Rotation), wanted, 0.01f);
	}
	CHECK_EQ(Stand(GizmoTool::Scale, GizmoAxes::Gimbal).Place.Kind, GizmoAxes::Local);
}

TEST_CASE_FIXTURE(GizmoFixture, "Along their own axes each goes its own way")
{
	Things = {{.Id = {1}, .Place = {.Position = {-1, 0, 0}, .Rotation = FromEulerDegrees({0, 90, 0})}},
		{.Id = {2}, .Place = {.Position = {1, 0, 0}}}};
	const GizmoPlace place = Stand(GizmoTool::Move, GizmoAxes::Local).Place;
	CheckNear(Apply({.Move = {0, 0, 2}}, place, Things[0].Place).Position, {1, 0, 0});
	CheckNear(Apply({.Move = {0, 0, 2}}, place, Things[1].Place).Position, {1, 0, 2});
}

TEST_CASE_FIXTURE(GizmoFixture, "Things are scaled as far as the handle is pulled, and never to nothing")
{
	const GizmoStand stand = Stand(GizmoTool::Scale);
	const vec3 cube(0, stand.Size * GizmoStand::CubeAt, 0);
	CheckNear(Pull(stand, GizmoPart::Y, cube, cube * 1.5f).Change().Scale, {1, 1.5f, 1});
	CheckNear(Pull(stand, GizmoPart::Y, cube, cube * -3.0f).Change().Scale, {1, 0.01f, 1});
	CheckNear(Pull(stand, GizmoPart::Y, cube, cube * 1.44f, {.TurnsSnapping = true}).Change().Scale, {1, 1.4f, 1});
	CheckNear(Pull(stand, GizmoPart::Y, cube, cube * -3.0f, {.TurnsSnapping = true}).Change().Scale, {1, 0.1f, 1});
	const GizmoDrag all = Pull(stand, GizmoPart::All, vec3(0), Picture.Eye.Rotation * vec3(stand.Size, 0, 0));
	CheckNear(all.Change().Scale, vec3(2), 0.02f);

	// A thing that is turned by a quarter grows along the axis of its own that lies there.
	Things[0].Place.Rotation = FromEulerDegrees({0, 90, 0});
	const GizmoPlace global = Stand(GizmoTool::Scale).Place;
	CheckNear(Apply({.Scale = {3, 1, 1}}, global, Things[0].Place).Scale, {1, 1, 3});
	const GizmoPlace local = Stand(GizmoTool::Scale, GizmoAxes::Local).Place;
	CheckNear(Apply({.Scale = {3, 1, 1}}, local, Things[0].Place).Scale, {3, 1, 1});
}

TEST_CASE_FIXTURE(GizmoFixture, "Moving in steps counts from where it stood, or from the world's zero")
{
	Things[0].Place.Position = {0.2f, 0, 0};
	Snapping.MovesInSteps = true;
	const GizmoStand stand = Stand(GizmoTool::Move);
	const vec3 at = stand.Place.At;
	const auto pulled = [&](vec3 by, GizmoPart part, GizmoDrag::Hand hand = {})
	{
		return Pull(stand, part, at + vec3(0.01f, 0, 0.01f), at + vec3(0.01f, 0, 0.01f) + by, hand)
			.Things()[0]
			.Place.Position;
	};
	CheckNear(pulled({0.6f, 0, 0.9f}, GizmoPart::XZ), {0.7f, 0, 1});
	CheckNear(pulled({0.6f, 0, 0.9f}, GizmoPart::XZ, {.TurnsSnapping = true}), {0.8f, 0, 0.9f});
	CheckNear(pulled({0.62f, 0, 0.9f}, GizmoPart::XZ, {.IsFine = true}), {0.8f, 0, 0.9f});
	Snapping.CountsFromZero = true;
	CheckNear(pulled({0.6f, 0, 0.9f}, GizmoPart::XZ), {1, 0, 1});
}

TEST_SUITE_END();
