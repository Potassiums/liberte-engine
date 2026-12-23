#include "Render/ReferenceImage.h"
#include "Render/Stage.h"

#include <doctest/doctest.h>

#include <algorithm>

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

TEST_SUITE_END();
