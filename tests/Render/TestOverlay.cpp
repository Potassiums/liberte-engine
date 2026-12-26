#include "Editor/View/ColliderLines.h"
#include "Engine/Physics/PhysicsComponents.h"
#include "Render/ReferenceImage.h"
#include "Render/Stage.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <utility>
#include <vector>

using namespace Engine;
using Tests::CheckAgainstReference;
using Tests::Stage;

TEST_SUITE_BEGIN("Overlay");

namespace
{

Image Draw(Stage& stage, const RenderOverlay& overlay, uvec2 size = {400, 300})
{
	const RenderView view{.Eye = stage.Eye, .Overlay = overlay, .Dither = false};
	Result<Image> image = stage.Renderer->Picture(GatherScene(*stage.Scene, stage.Renderer->Animations()), view, size);
	REQUIRE(image);
	CHECK_EQ(stage.Errors(), 0);
	return image.Take();
}

int DifferenceAt(const Image& a, const Image& b, int x, int y)
{
	int most = 0;
	for (size_t i = 0; i < 3; i++)
		most = std::max(most, std::abs(a.At(uint32_t(x), uint32_t(y))[i] - b.At(uint32_t(x), uint32_t(y))[i]));
	return most;
}

// Straight from above, so that a metre is 30 pixels: 10 metres from the upper to the lower edge.
void LookDown(Stage& stage)
{
	stage.Eye.Position = {0, 20, 0};
	stage.Eye.Rotation = FromEulerDegrees({-90, 0, 0});
	stage.Eye.Lens.Kind = Projection::Orthographic;
	stage.Eye.Lens.Height = 10;
}

Material Black()
{
	Material material;
	material.Color = {0, 0, 0, 1};
	material.IsUnlit = true;
	return material;
}

} // namespace

TEST_CASE("What is selected has a line around it, and the ground a grid")
{
	Stage stage;
	stage.SetSky({.Color = vec3(0.35f, 0.4f, 0.5f)});
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", {0, 0, 0}, {-50, 30, 0}), {});
	const Material grey{.Color = {0.5f, 0.5f, 0.5f, 1}, .Roughness = 0.7f}, warm{.Color = {0.7f, 0.4f, 0.2f, 1}};
	stage.Put("Wall", "Cube", grey, {0.4f, 1, -0.5f}, vec3(0), {1.4f, 2, 0.2f});
	const Entity behind = stage.Put("Behind", "Sphere", warm, {-0.6f, 0.8f, -2.5f}, vec3(0), vec3(1.6f));
	const Entity main = stage.Put("Main", "Cube", warm, {2, 0.5f, 0.6f}, {0, 30, 0});
	stage.Look({2.5f, 2.6f, 6.5f}, {0.4f, 0.6f, 0});
	const Image image = Draw(stage, {.Outlined = {behind}, .MainOutlined = {main}, .HasGrid = true}, {960, 540});
	CHECK_EQ(CheckAgainstReference("Overlay", image), "");
}

TEST_CASE("The line lies around a thing and changes nothing on it")
{
	Stage stage;
	LookDown(stage);
	const Entity cube = stage.Put("Cube", "Cube", {.IsUnlit = true}, vec3(0), vec3(0), vec3(2)); // 60 pixels wide.
	const Image without = Draw(stage, {}), with = Draw(stage, {.MainOutlined = {cube}, .OutlineWidth = 2});
	const int left = 200 - 30, right = 200 + 30, top = 150 - 30, bottom = 150 + 30;
	for (int y = 0; y < 300; y++)
		for (int x = 0; x < 400; x++)
		{
			const int across = std::max({left - x, x - (right - 1), 0}),
					  down = std::max({top - y, y - (bottom - 1), 0});
			const float away = std::hypot(static_cast<float>(across), static_cast<float>(down));
			INFO(x, " ", y);
			if (away == 0 || away > 3.5f) // On it, and beyond the line.
				REQUIRE_EQ(DifferenceAt(without, with, x, y), 0);
			else if (away <= 1.5f)
				REQUIRE_GT(DifferenceAt(without, with, x, y), 60);
		}
	// Without anything that is outlined the picture is the one it would have been.
	const Image after = Draw(stage, {});
	CHECK(after.Pixels == without.Pixels);
}

TEST_CASE("What is hidden has a weaker line, and the main one goes over the others")
{
	Stage stage;
	LookDown(stage);
	stage.SetSky({.Color = vec3(0)});
	const Material plain = Black();
	const Entity low = stage.Put("Low", "Cube", plain, vec3(0), vec3(0), vec3(2));
	stage.Put("Roof", "Cube", plain, {2, 5, 0}, vec3(0), {4, 1, 9}); // Over its right half.
	const RenderOverlay one{.Outlined = {low}};
	const Image without = Draw(stage, {}), with = Draw(stage, one);
	const int open = DifferenceAt(without, with, 185, 119), hidden = DifferenceAt(without, with, 215, 119);
	CHECK_GT(hidden, 20);
	CHECK_GT(open, hidden * 2);

	const Entity high = stage.Put("High", "Cube", plain, {-2, 0, 0}, vec3(0), vec3(2)); // Beside it, edge to edge.
	const Image both = Draw(stage,
		{.Outlined = {low}, .MainOutlined = {high}, .OutlineColor = {1, 0, 0, 1}, .MainOutlineColor = {0, 1, 0, 1}});
	CHECK_GT(both.At(170, 150)[1], 200); // On the pixel of the other one that touches it.
	CHECK_EQ(both.At(170, 150)[0], 0);
	CHECK_GT(both.At(185, 119)[0], 200);
}

TEST_CASE("A second colour goes around the line, and a faint glow lies beyond it")
{
	Stage stage;
	LookDown(stage);
	stage.SetSky({.Color = vec3(0)});
	const Entity cube = stage.Put("Cube", "Cube", Black(), vec3(0), vec3(0), vec3(2)); // From 170 to 230 pixels across.
	RenderOverlay overlay{.MainOutlined = {cube}, .OutlineWidth = 2, .MainOutlineColor = {1, 0, 0, 1}};
	overlay.OutlineRun = {0, 1, 0};
	const auto isRun = [](const Image& image, int x, int y)
	{
		const auto pixel = image.At(uint32_t(x), uint32_t(y));
		CHECK_GT(std::max(pixel[0], pixel[1]), 100);
		return pixel[1] > pixel[0];
	};
	const Image first = Draw(stage, overlay);
	CHECK(isRun(first, 230, 150));
	CHECK_FALSE(isRun(first, 169, 150));
	overlay.OutlineClock = 1; // A quarter of the way round, as a clock goes.
	const Image second = Draw(stage, overlay);
	CHECK(isRun(second, 200, 180));
	CHECK_FALSE(isRun(second, 200, 119));
	overlay.OutlineClock = 2;
	const Image third = Draw(stage, overlay);
	CHECK(isRun(third, 169, 150));
	CHECK_FALSE(isRun(third, 230, 150));

	overlay.GlowWidth = 9;
	overlay.OutlineClock = 0;
	const Image bright = Draw(stage, overlay);
	overlay.OutlineClock = 1.5; // Half of its pulse.
	const Image dim = Draw(stage, overlay);
	const auto glowAt = [&](const Image& image, int x) { return DifferenceAt(image, first, x, 150); };
	CHECK_GT(glowAt(dim, 235), 0);
	CHECK_LE(glowAt(dim, 235), glowAt(bright, 235));
	CHECK_LT(glowAt(bright, 235), 90); // Never as strong as the line.
	CHECK_EQ(glowAt(bright, 245), 0);
	CHECK_EQ(DifferenceAt(bright, first, 200, 150), 0); // Nor on the thing.
}

TEST_CASE("The grid lies where the ground is, a metre apart, and behind what stands on it")
{
	Stage stage;
	LookDown(stage);
	stage.SetSky({.Color = vec3(0)});
	const RenderOverlay grid{.HasGrid = true};
	const Image image = Draw(stage, grid);
	const auto brightness = [&](const Image& of, int x, int y)
	{
		const auto pixel = of.At(uint32_t(x), uint32_t(y));
		return pixel[0] + pixel[1] + pixel[2];
	};
	// Lines lie between two pixels here, and each gets half of one.
	for (const int metres : {-4, -3, -1, 1, 2, 4})
	{
		INFO(metres);
		CHECK_GT(brightness(image, 200 + metres * 30, 165), 20);
		CHECK_GT(brightness(image, 215, 150 + metres * 30), 20);
		CHECK_EQ(brightness(image, 215 + metres * 30, 165), 0); // Between them.
	}
	const auto alongX = image.At(215, 150), alongZ = image.At(200, 165);
	CHECK_GT(alongX[0], alongX[2] * 2); // Red.
	CHECK_GT(alongZ[2], alongZ[0] * 2); // Blue.

	stage.Put("Box", "Cube", Black(), {-1, 1, 0}, vec3(0), vec3(1.5f));
	const Image hidden = Draw(stage, grid);
	CHECK_EQ(brightness(hidden, 170, 165), 0);
	CHECK_GT(brightness(hidden, 230, 165), 20);
	// From below as well.
	stage.Eye.Position = {0, -20, 0};
	stage.Eye.Rotation = FromEulerDegrees({90, 0, 0});
	CHECK_GT(brightness(Draw(stage, grid), 230, 165), 20);
	// And nothing where the ground cannot be seen.
	stage.Eye.Position = {0, 5, 0};
	stage.Eye.Rotation = FromEulerDegrees({10, 0, 0});
	stage.Eye.Lens = {};
	stage.Eye.Lens.FieldOfView = 15;
	const Image up = Draw(stage, grid);
	CHECK(std::ranges::all_of(up.Pixels, [&](auto value) { return int(value) == 0 || int(value) == 255; }));
}

TEST_CASE("From any height the grid has lines, but never too many")
{
	Stage stage;
	stage.SetSky({.Color = vec3(0)});
	for (const float height : {0.5f, 5.0f, 60.0f, 900.0f, 20000.0f})
	{
		INFO(height);
		stage.Eye.Position = {0.3f * height, height, 0.3f * height};
		stage.Eye.Rotation = FromEulerDegrees({-90, 0, 0});
		const Image image = Draw(stage, {.HasGrid = true});
		int lit = 0;
		for (uint32_t y = 0; y < image.Height; y++)
			for (uint32_t x = 0; x < image.Width; x++)
				lit += image.At(x, y)[1] > 6 ? 1 : 0;
		const double share = double(lit) / (image.Width * image.Height);
		CHECK_GT(share, 0.001);
		CHECK_LT(share, 0.35);
	}
}

TEST_CASE("Lines lie where they are in the world, and are weaker behind something")
{
	Stage stage;
	LookDown(stage);
	stage.SetSky({.Color = vec3(0)});
	stage.Put("Roof", "Cube", Black(), {1, 5, 1}, vec3(0), vec3(1)); // From 215 to 245 across, 165 to 195 down.
	const vec4 red{1, 0, 0, 1}, green{0, 1, 0, 1};
	const Image image = Draw(stage,
		{.Lines = {{{-2, 0, 1}, {2, 0, 1}, red}, {{-3, 0, -2}, {-3, 0, 2}, green}, {{3, 0, 3}, {4, 0, 4}, green}},
			.LineWidth = 4});
	const auto at = [&](int x, int y) { return image.At(uint32_t(x), uint32_t(y)); };
	for (const int x : {142, 200, 210, 250, 258})
	{
		INFO(x);
		CHECK_GT(at(x, 180)[0], 250);
		CHECK_GT(at(x, 179)[0], 250);
		CHECK_EQ(at(x, 184)[0], 0);
		CHECK_EQ(at(x, 175)[0], 0);
	}
	CHECK_EQ(at(134, 180)[0], 0);
	CHECK_EQ(at(266, 180)[0], 0);
	const int hidden = at(230, 180)[0];
	CHECK_GT(hidden, 60);
	CHECK_LT(hidden, 120);
	for (const int y : {92, 150, 208})
		CHECK_GT(at(110, y)[1], 250);
	CHECK_GT(at(305, 255)[1], 250); // Neither along nor across.
	CHECK_EQ(at(312, 248)[1], 0);
}

TEST_CASE("A line can have its own width, and say how much of it is seen behind something")
{
	Stage stage;
	LookDown(stage);
	stage.SetSky({.Color = vec3(0)});
	stage.Put("Roof", "Cube", Black(), {1, 5, 1}, vec3(0), {1, 1, 4}); // From 215 to 245 across.
	const vec4 red{1, 0, 0, 1};
	const Image image = Draw(stage, {.Lines = {{.From = {-2, 0, 0}, .To = {2, 0, 0}, .Color = red},
										 {.From = {-2, 0, 1}, .To = {2, 0, 1}, .Color = red, .Width = 10, .Behind = 0},
										 {.From = {-2, 0, 2}, .To = {2, 0, 2}, .Color = red, .Width = 10, .Behind = 1}},
										.LineWidth = 2});
	const auto at = [&](int x, int y) { return int(image.At(uint32_t(x), uint32_t(y))[0]); };
	CHECK_GT(at(180, 150), 250);
	CHECK_EQ(at(180, 153), 0);
	for (const int y : {180, 210})
	{
		INFO(y);
		CHECK_GT(at(180, y + 3), 250);
		CHECK_EQ(at(180, y + 7), 0);
	}
	CHECK_EQ(at(230, 180), 0);
	CHECK_GT(at(230, 210), 250);
}

TEST_CASE("A face lies where it is in the world, seen from both sides, under the lines")
{
	Stage stage;
	LookDown(stage);
	stage.SetSky({.Color = vec3(0)});
	stage.Put("Roof", "Cube", Black(), {1.5f, 5, 0}, vec3(0), {1, 1, 9}); // From 230 to 260 across.
	const vec4 half{0, 1, 0, 0.5f};
	const RenderFace square{.Corners = {vec3(-2, 0, -1), vec3(2, 0, -1), vec3(2, 0, 1), vec3(-2, 0, 1)}, .Color = half};
	const RenderFace triangle{
		.Corners = {vec3(-2, 0, 2), vec3(0, 0, 2), vec3(-2, 0, 4), vec3(-2, 0, 4)}, .Color = half, .Behind = 0};
	const RenderOverlay overlay{
		.Faces = {square, triangle}, .Lines = {{{-2, 0, 0}, {2, 0, 0}, {1, 0, 0, 1}}}, .LineWidth = 4};
	const Image image = Draw(stage, overlay);
	const auto at = [&](int x, int y) { return image.At(uint32_t(x), uint32_t(y)); };
	for (const int x : {142, 200, 228})
		CHECK_EQ(int(at(x, 135)[1]), doctest::Approx(128).epsilon(0.02));
	CHECK_EQ(int(at(245, 135)[1]), doctest::Approx(128 * 0.35).epsilon(0.05)); // Under the roof.
	CHECK_EQ(at(138, 135)[1], 0);
	CHECK_EQ(at(200, 118)[1], 0);
	CHECK_GT(at(200, 150)[0], 250); // The line over it.
	CHECK_GT(at(145, 215)[1], 100); // The triangle's own corner, and beside its long side.
	CHECK_EQ(at(195, 265)[1], 0);

	// From below it is the same one.
	stage.Eye.Position = {0, -20, 0};
	stage.Eye.Rotation = FromEulerDegrees({90, 0, 0});
	CHECK_GT(Draw(stage, overlay).At(200, 160)[1], 100);

	// One that goes on behind the eye is cut off there: on the ground, up to just below the middle.
	stage.Eye.Position = {0, 1, 0};
	stage.Eye.Rotation = quat(1, 0, 0, 0);
	stage.Eye.Lens = {};
	const RenderFace ground{
		.Corners = {vec3(-90, 0, -90), vec3(90, 0, -90), vec3(90, 0, 90), vec3(-90, 0, 90)}, .Color = half};
	const Image cut = Draw(stage, {.Faces = {ground}});
	for (const int x : {5, 200, 395})
	{
		CHECK_GT(cut.At(uint32_t(x), 290)[1], 100);
		CHECK_GT(cut.At(uint32_t(x), 170)[1], 100);
		CHECK_EQ(cut.At(uint32_t(x), 145)[1], 0);
	}
}

TEST_CASE("Of a line that goes on behind the eye only the part before it is drawn")
{
	Stage stage;
	stage.SetSky({.Color = vec3(0)});
	stage.Eye.Position = {0, 1, 0};
	stage.Eye.Rotation = quat(1, 0, 0, 0);
	const vec4 red{1, 0, 0, 1};
	const Image without = Draw(stage, {});
	for (const bool isTurned : {false, true})
	{
		const vec3 before(0, 0, -50), behind(0, 0, 10);
		const Image image =
			Draw(stage, {.Lines = {{isTurned ? behind : before, isTurned ? before : behind, red}}, .LineWidth = 3});
		// From the lower edge up to just below the middle, and nowhere above it.
		for (const int y : {160, 200, 298})
			CHECK_GT(image.At(200, uint32_t(y))[0], 200);
		for (int y = 0; y < 150; y++)
			REQUIRE_EQ(DifferenceAt(image, without, 200, y), 0);
	}
	const Image image = Draw(stage, {.Lines = {{{-5, 0, 1}, {5, 2, 3}, red}, {{0, 0, 5}, {0, 0, 9}, red}}});
	CHECK(image.Pixels == without.Pixels);
}

TEST_CASE("What is solid is outlined")
{
	Stage stage;
	stage.SetSky({.Color = vec3(0.35f, 0.4f, 0.5f)});
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", {0, 0, 0}, {-50, 30, 0}), {});
	const Material grey{.Color = {0.5f, 0.5f, 0.5f, 1}, .Roughness = 0.7f}, warm{.Color = {0.7f, 0.4f, 0.2f, 1}};
	const auto solid = [&](Entity entity, const Collider& collider) { stage.Scene->Add(entity, collider); };
	solid(stage.Put("Floor", "Cube", grey, {0, -0.1f, 0}, vec3(0), {7, 0.2f, 4}), {});
	solid(stage.Put("Crate", "Cube", warm, {-2.4f, 0.5f, 0}, {0, 30, 0}), {});
	solid(stage.Put("Ball", "Sphere", warm, {-0.8f, 0.5f, 0.6f}), {.Shape = ColliderShape::Sphere});
	solid(stage.Put("Figure", "Cube", warm, {0.6f, 0.9f, 0}, vec3(0), {0.5f, 1.8f, 0.4f}),
		{.Shape = ColliderShape::Capsule, .Radius = 0.6f, .Height = 1});
	solid(stage.Put("Ramp", {1.6f, 0, 0}),
		{.Shape = ColliderShape::Polygon, .Points = {{0, 0}, {1.4f, 0}, {1.4f, 0.8f}}});
	solid(stage.Put("Ledge", "Cube", warm, {0.6f, 2.3f, 0}, vec3(0), {1.6f, 0.1f, 1}), {.IsOneWay = true});
	solid(stage.Put("Door", {-2.4f, 1, -1.2f}), {.Size = {1.4f, 2, 0.3f}, .IsTrigger = true}); // Partly hidden.
	stage.Look({2.6f, 2.9f, 6.5f}, {-0.1f, 1, 0});
	Editor::SceneShapes shapes(stage.Assets);
	const auto draw = [&]
	{
		return Draw(
			stage, {.Lines = Editor::LinesOfColliders(*stage.Scene, shapes, stage.Renderer->Animations())}, {960, 540});
	};
	CHECK_EQ(CheckAgainstReference("Colliders", draw()), "");

	// In a flat scene there are only outlines in the plane.
	stage.Scene->Add(stage.Put("Physics", vec3(0)), PhysicsRules{.IsFlat = true});
	stage.Eye.Position = {0, 1.2f, 20};
	stage.Eye.Rotation = quat(1, 0, 0, 0);
	stage.Eye.Lens = {.Kind = Projection::Orthographic, .Height = 4};
	CHECK_EQ(CheckAgainstReference("CollidersFlat", draw()), "");
}

TEST_CASE("A model is solid by its triangles, as one hull or part by part")
{
	Stage stage;
	stage.SetSky({.Color = vec3(0.35f, 0.4f, 0.5f)});
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", {0, 0, 0}, {-50, 30, 0}), {});
	const Material warm{.Color = {0.7f, 0.4f, 0.2f, 1}};
	const auto makeTable = [&](float x)
	{
		const Entity table = stage.Put("Table", {x, 0, 0}, {0, 20, 0});
		const auto add = [&](const char* shape, const vec3& at, const vec3& size)
		{
			const Entity part = stage.Put("Part", shape, warm, at, vec3(0), size);
			stage.Scene->SetParent(part, table);
			return part;
		};
		std::vector<Entity> parts{add("Cube", {0, 1, 0}, {1.6f, 0.1f, 1})};
		for (const vec2 leg : {vec2(-0.7f, -0.4f), {0.7f, -0.4f}, {-0.7f, 0.4f}, {0.7f, 0.4f}})
			parts.push_back(add("Cylinder", {leg.x, 0.475f, leg.y}, {0.12f, 0.95f, 0.12f}));
		return std::pair(table, parts);
	};
	stage.Scene->Add(makeTable(-2.2f).first, Collider{.Shape = ColliderShape::Mesh});
	stage.Scene->Add(makeTable(0).first, Collider{.Shape = ColliderShape::Convex});
	for (const Entity part : makeTable(2.2f).second)
		stage.Scene->Add(part, Collider{.Shape = ColliderShape::Convex});
	stage.Look({1.2f, 2.6f, 5.6f}, {0, 0.4f, 0});
	Editor::SceneShapes shapes(stage.Assets);
	const Image image = Draw(
		stage, {.Lines = Editor::LinesOfColliders(*stage.Scene, shapes, stage.Renderer->Animations())}, {960, 540});
	CHECK_EQ(CheckAgainstReference("CollidersOfMeshes", image), "");
}

TEST_CASE("Joints show whom they hold and how far they can go")
{
	Stage stage;
	stage.SetSky({.Color = vec3(0.35f, 0.4f, 0.5f)});
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", {0, 0, 0}, {-50, 30, 0}), {});
	const Material grey{.Color = {0.5f, 0.5f, 0.5f, 1}, .Roughness = 0.7f}, warm{.Color = {0.7f, 0.4f, 0.2f, 1}};
	World& scene = *stage.Scene;
	const auto make = [&](const char* name, const char* shape, const vec3& at, const vec3& size, bool moves)
	{
		const Entity entity = stage.Put(name, shape, moves ? warm : grey, at, vec3(0), size);
		scene.Add(entity, Collider());
		if (moves)
			scene.Add(entity, Body());
		return entity;
	};
	const auto hold = [&](Entity entity, Joint joint, Entity other = Entity::None)
	{
		if (other != Entity::None)
			joint.Other = scene.IdOf(other);
		scene.Add(entity, joint);
	};
	const Entity frame = make("Frame", "Cube", {-4, 1, 0}, {0.2f, 2, 0.2f}, false);
	hold(make("Door", "Cube", {-3.3f, 1, 0}, {1.2f, 2, 0.06f}, true),
		{.Position = {-0.5f, 0, 0}, .HasLimits = true, .Least = -20, .Most = 100}, frame);
	const Entity rail = make("Rail", "Cube", {-1.4f, 2.6f, 0}, {1.4f, 0.1f, 0.1f}, false);
	hold(make("Lift", "Cube", {-1.4f, 0.4f, 0}, {1, 0.1f, 1}, true),
		{.Kind = JointKind::Slider, .HasLimits = true, .Least = -0.3f, .Most = 1.5f}, rail);
	const Entity axle = make("Axle", "Cube", {0.6f, 0.5f, 0}, {0.3f, 0.2f, 0.8f}, true);
	hold(make("Wheel", "Sphere", {0.6f, 0.5f, 0.8f}, vec3(0.8f), true), {.Axis = {0, 0, 1}}, axle);
	const Entity beam = make("Beam", "Cube", {2.6f, 2.6f, 0}, {3, 0.1f, 0.1f}, false);
	hold(make("Lamp", "Cube", {1.8f, 1.9f, 0}, {0.1f, 1, 0.1f}, true),
		{.Kind = JointKind::Ball, .Position = {0, 0.5f, 0}, .HasLimits = true, .Most = 35}, beam);
	hold(make("Weight", "Sphere", {2.7f, 1.3f, 0}, vec3(0.4f), true),
		{.Kind = JointKind::Distance, .OtherPosition = {0.1f, 0, 0}}, beam);
	hold(make("Sign", "Cube", {3.7f, 2.2f, 0}, {0.7f, 0.5f, 0.05f}, true),
		{.Kind = JointKind::Fixed, .Position = {0, 0.5f, 0}}, beam);
	hold(make("Loose", "Cube", {3.7f, 0.4f, 0}, vec3(0.5f), false), {.Position = {0, 0.8f, 0}}, beam); // Has no Body.
	stage.Look({0.8f, 3, 8}, {0, 1.2f, 0});
	Editor::SceneShapes shapes(stage.Assets);
	const auto draw = [&]
	{
		return Draw(
			stage, {.Lines = Editor::LinesOfColliders(*stage.Scene, shapes, stage.Renderer->Animations())}, {960, 540});
	};
	CHECK_EQ(CheckAgainstReference("Joints", draw()), "");

	scene.Add(stage.Put("Physics", vec3(0)), PhysicsRules{.IsFlat = true});
	stage.Eye.Position = {0, 1.3f, 20};
	stage.Eye.Rotation = quat(1, 0, 0, 0);
	stage.Eye.Lens = {.Kind = Projection::Orthographic, .Height = 5};
	CHECK_EQ(CheckAgainstReference("JointsFlat", draw()), "");
}

TEST_SUITE_END();
