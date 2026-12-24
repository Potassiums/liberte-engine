#include "Editor/View/SceneShapes.h"
#include "Editor/View/ViewCamera.h"
#include "Engine/Animation/SpriteAnimator.h"
#include "Engine/Core/Image.h"
#include "Engine/Reflect/Value.h"
#include "Render/ReferenceImage.h"
#include "Render/Stage.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <format>
#include <functional>
#include <map>
#include <random>

using namespace Engine;
using Tests::Stage;

TEST_SUITE_BEGIN("Sprites");

namespace
{

using Color = std::array<uint8_t, 4>;
constexpr Color Red{230, 40, 30, 255}, Green{30, 200, 60, 255}, Blue{40, 60, 220, 255}, White{255, 255, 255, 255},
	Black{0, 0, 0, 255}, None{0, 0, 0, 0}, Yellow{240, 220, 20, 255};

// A flat scene in which colours arrive on the screen as they are in the file, seen so that a metre is `pixels` pixels.
struct FlatStage : Stage
{
	explicit FlatStage(uvec2 size = {64, 48}, float pixels = 16)
		: Size(size)
	{
		SetSky({.Color = vec3(0)});
		Scene->Add<PostEffects>(
			Put("Effects", {0, 0, 0}), {.Tone = Tonemapper::None, .Bloom = 0, .Occlusion = 0, .AntiAliasing = false});
		Eye.Position = {0, 0, 10};
		Eye.Lens.Kind = Projection::Orthographic;
		Eye.Lens.Height = static_cast<float>(size.y) / pixels;
	}
	AssetId AddPicture(const char* name, uvec2 size, const std::function<Color(uint32_t x, uint32_t y)>& at,
		const char* settings = "{}")
	{
		Image image(size.x, size.y);
		for (uint32_t y = 0; y < size.y; y++)
			for (uint32_t x = 0; x < size.x; x++)
				std::ranges::copy(at(x, y), image.At(x, y));
		REQUIRE(SavePng(Folder / name, image).IsOk());
		REQUIRE(Assets.Refresh().empty());
		const AssetId id = Id(name);
		Set(id, settings);
		return id;
	}
	void Set(AssetId texture, const char* settings)
	{
		AnyValue values = Assets.ReadValues(texture).Take();
		const Result<void> good = SetFields(values.GetType(), values.Data(), *ReadJson(settings), "Texture");
		REQUIRE_MESSAGE(good.IsOk(), good.GetError().Describe());
		REQUIRE(Assets.WriteValues(texture, values).IsOk());
	}
	Entity Sprite(vec3 at, const SpriteRenderer& sprite, vec3 degrees = vec3(0))
	{
		const Entity entity = Put("Sprite", at, degrees);
		Scene->Add<SpriteRenderer>(entity, sprite);
		return entity;
	}
	Image Draw()
	{
		Image image = Picture(Size);
		CHECK_EQ(Errors(), 0);
		return image;
	}

	uvec2 Size;
};

Color At(const Image& image, int x, int y)
{
	const uint8_t* pixel = image.At(static_cast<uint32_t>(x), static_cast<uint32_t>(y));
	return {pixel[0], pixel[1], pixel[2], pixel[3]};
}

bool IsNear(const Color& a, const Color& b, int tolerance = 1)
{
	return std::ranges::equal(a, b, [&](uint8_t x, uint8_t y) { return std::abs(x - y) <= tolerance; });
}

std::string Name(const Color& color)
{
	for (const auto& [name, known] :
		std::initializer_list<std::pair<const char*, Color>>{{"R", Red}, {"G", Green}, {"B", Blue}, {"W", White},
			{".", Black}, {"Y", Yellow}, {"M", {255, 0, 255, 255}}, {"m", {39, 0, 39, 255}}})
		if (IsNear(color, known))
			return name;
	return "?";
}

// The colours of so many places in a row, `step` pixels apart.
std::string Row(const Image& image, int x, int y, int count, int step, int stepY = 0)
{
	std::string out;
	for (int i = 0; i < count; i++)
		out += Name(At(image, x + i * step, y + i * stepY));
	return out;
}

// 4 x 4 pixels in four squares: red and green above, blue and white below.
Color Quarters(uint32_t x, uint32_t y)
{
	return y < 2 ? (x < 2 ? Red : Green) : (x < 2 ? Blue : White);
}

} // namespace

TEST_CASE("A sprite is as large as its pixels say, and turns around its pivot")
{
	FlatStage stage;
	const AssetId picture =
		stage.AddPicture("Quarters.png", {4, 4}, Quarters, R"({"Filter": "Pixelated", "Sheet.PixelsPerMetre": 4})");
	const Entity sprite = stage.Sprite({0, 0, 0}, {.Texture = picture});
	auto& renderer = *stage.Scene->TryGet<SpriteRenderer>(sprite);
	// The picture is 64 x 48 and its middle at 32, 24. A metre is 16 pixels, so each quarter of the sprite is eight
	// wide.
	const auto quarters = [&]
	{
		const Image image = stage.Draw();
		std::string out;
		for (const int y : {12, 20, 28, 36})
			out += Row(image, 20, y, 4, 8) + (y < 36 ? "|" : "");
		return out;
	};
	CHECK_EQ(quarters(), "....|.RG.|.BW.|....");
	const Image image = stage.Draw();
	CHECK_EQ(Row(image, 23, 20, 2, 1), ".R"); // Not a pixel wider.
	CHECK_EQ(Row(image, 39, 20, 2, 1), "G.");
	CHECK_EQ(Row(image, 28, 15, 2, 0, 1), ".R");
	CHECK_EQ(Row(image, 28, 31, 2, 0, 1), "B.");
	renderer.IsFlippedX = true;
	CHECK_EQ(quarters(), "....|.GR.|.WB.|....");
	renderer.IsFlippedY = true;
	CHECK_EQ(quarters(), "....|.WB.|.GR.|....");
	renderer = {.Texture = picture, .Size = {2, 0}};
	CHECK_EQ(quarters(), "....|RRGG|BBWW|...."); // Wider, but as high as before.
	renderer.Size = {0, 0};

	stage.Set(picture, R"({"Sheet.Pivot": [0, 0]})");
	CHECK_EQ(quarters(), "..RG|..BW|....|....");
	renderer.IsFlippedX = true; // Around the pivot, not where it was.
	CHECK_EQ(quarters(), "GR..|WB..|....|....");
	renderer.IsFlippedX = false;
	stage.Scene->TryGet<Transform>(sprite)->Rotation = FromEulerDegrees({0, 0, 90});
	CHECK_EQ(quarters(), "GW..|RB..|....|....");
}

TEST_CASE("Frames of a sheet show nothing of their neighbours, from near and from far")
{
	FlatStage stage({96, 64}, 16);
	// Cells of 8 x 8 pixels of one colour each, without anything between them.
	const Color colors[] = {Red, Green, Blue, White, Yellow, Red};
	const AssetId sheet = stage.AddPicture(
		"Sheet.png", {24, 16}, [&](uint32_t x, uint32_t y) { return colors[y / 8 * 3 + x / 8]; },
		R"({"Sheet.CellSize": [8, 8], "Sheet.PixelsPerMetre": 8})");
	const Entity sprite = stage.Sprite({0.03f, 0.021f, 0}, {.Texture = sheet});
	auto& renderer = *stage.Scene->TryGet<SpriteRenderer>(sprite);
	for (const char* filter : {R"({"Filter": "Smooth"})", R"({"Filter": "Pixelated"})"})
	{
		stage.Set(sheet, filter);
		for (const float size : {3.7f, 1.0f, 0.51f, 0.24f, 0.13f}) // From 59 pixels to 2.
			for (int frame = 0; frame < 6; frame++)
			{
				renderer.Size = vec2(size);
				renderer.Frame = frame;
				const Image image = stage.Draw();
				int others = 0, own = 0;
				for (int y = 0; y < 64; y++)
					for (int x = 0; x < 96; x++)
						if (IsNear(At(image, x, y), colors[frame], 2))
							own++;
						else if (At(image, x, y) != Black)
							others++;
				CAPTURE(filter);
				CAPTURE(size);
				CAPTURE(frame);
				CHECK_EQ(others, 0);
				CHECK_LE(std::abs(own - size * size * 256), size * 32 + 2); // By where its edges are.
			}
	}
	// One it has not is there for everyone to see, and as large as the others.
	renderer = {.Texture = sheet, .Frame = 6};
	CHECK_EQ(Name(At(stage.Draw(), 48, 32)).find_first_not_of("Mm"), std::string::npos);
}

TEST_CASE("Pixels are squares with sharp edges at whole sizes, and of one width at others")
{
	const auto checkered = [](uint32_t x, uint32_t y) { return (x + y) % 2 == 0 ? White : Black; };
	{
		FlatStage stage({60, 60}, 3 * 8);
		const AssetId picture = stage.AddPicture(
			"Checkered.png", {8, 8}, checkered, R"({"Filter": "Pixelated", "Sheet.PixelsPerMetre": 8})");
		stage.Sprite({0, 0, 0}, {.Texture = picture});
		const Image image = stage.Draw(); // Each of its pixels is three of the screen's wide, from 18, 18.
		int wrong = 0;
		for (int y = 0; y < 24; y++)
			for (int x = 0; x < 24; x++)
				wrong += At(image, 18 + x, 18 + y) != ((x / 3 + y / 3) % 2 == 0 ? White : Black);
		CHECK_EQ(wrong, 0);
	}
	// 2.6 pixels wide: a sharp one would be two and three wide by turns. In light, all of them are the same.
	FlatStage stage({128, 32}, 2.6f * 8);
	const AssetId stripes = stage.AddPicture(
		"Stripes.png", {32, 8}, [](uint32_t x, uint32_t) { return x % 2 == 0 ? White : Black; },
		R"({"Filter": "Pixelated", "Sheet.PixelsPerMetre": 8})");
	stage.Sprite({0, 0, 0}, {.Texture = stripes});
	const Image image = stage.Draw();
	std::vector<double> widths;
	double width = 0;
	for (int x = 0; x < 128; x++)
	{
		const double value = At(image, x, 16)[0] / 255.0;
		const double light = value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
		width += light;
		if (light < 0.001 && width > 0)
			widths.push_back(std::exchange(width, 0));
	}
	REQUIRE_EQ(widths.size(), 16);
	for (size_t i = 1; i < widths.size(); i++) // The first one ends where the sprite does, with a hard edge.
		CHECK_EQ(widths[i], doctest::Approx(2.6).epsilon(0.03));
}

TEST_CASE("Nothing of the colour of invisible pixels is seen around a shape")
{
	FlatStage stage({96, 96}, 16);
	stage.SetSky({.Color = vec3(1)});
	// A white disc; what is around it is invisible, but green.
	const auto disc = [](uint32_t x, uint32_t y) -> Color
	{ return glm::length(vec2(x, y) - vec2(15.5f)) < 12 ? White : Color{0, 255, 0, 0}; };
	const AssetId picture = stage.AddPicture("Disc.png", {32, 32}, disc, R"({"Sheet.PixelsPerMetre": 32})");
	const Entity sprite = stage.Sprite({0.01f, 0.02f, 0}, {.Texture = picture});
	for (const float size : {5.0f, 1.0f, 0.4f})
	{
		stage.Scene->TryGet<SpriteRenderer>(sprite)->Size = vec2(size);
		const Image image = stage.Draw(); // White on white.
		int wrong = 0;
		for (int y = 0; y < 96; y++)
			for (int x = 0; x < 96; x++)
				wrong += IsNear(At(image, x, y), White, 1) ? 0 : 1;
		CAPTURE(size);
		CHECK_EQ(wrong, 0);
	}
}

TEST_CASE("Layers come first, then what is nearer, then height, then the outliner")
{
	FlatStage stage;
	const auto square = [&](vec3 at, vec4 color, int layer = 0, bool sorts = false)
	{ return stage.Sprite(at, {.Color = color, .Layer = layer, .SortsByHeight = sorts}); };
	const vec4 red(1, 0, 0, 1), green(0, 1, 0, 1), blue(0, 0, 1, 1);
	const auto middle = [&] { return At(stage.Draw(), 32, 24); };
	const Color pureRed{255, 0, 0, 255}, pureGreen{0, 255, 0, 255}, pureBlue{0, 0, 255, 255};
	const Entity first = square({0, 0, 0}, red), second = square({0.2f, 0.2f, 0}, green);
	CHECK_EQ(middle(), pureGreen);                             // The later one in the outliner.
	stage.Scene->TryGet<Transform>(first)->Position.z = 0.01f; // Nearer.
	CHECK_EQ(middle(), pureRed);
	stage.Scene->TryGet<Transform>(first)->Position.z = 0.0001f; // Not by enough to count.
	CHECK_EQ(middle(), pureGreen);
	stage.Scene->TryGet<SpriteRenderer>(first)->SortsByHeight = true; // Covers what does not sort by height.
	CHECK_EQ(middle(), pureRed);
	stage.Scene->TryGet<SpriteRenderer>(second)->SortsByHeight = true;
	CHECK_EQ(middle(), pureRed); // It stands lower.
	stage.Scene->TryGet<Transform>(second)->Position.y = -0.2f;
	CHECK_EQ(middle(), pureGreen);
	stage.Scene->TryGet<Transform>(first)->Position.z = 5;
	stage.Scene->TryGet<SpriteRenderer>(second)->Layer = 1; // Whatever is nearer.
	CHECK_EQ(middle(), pureGreen);
	const Entity third = square({0, 0, 0}, blue, -1);
	CHECK_EQ(middle(), pureGreen);
	stage.Scene->TryGet<SpriteRenderer>(third)->Layer = 2;
	CHECK_EQ(middle(), pureBlue);

	// Seen from the side, and by an eye with perspective, what lies in one plane keeps its order.
	stage.Scene->TryGet<SpriteRenderer>(third)->Layer = -1;
	for (const Entity entity : {first, second})
	{
		*stage.Scene->TryGet<SpriteRenderer>(entity) = {.Color = entity == first ? red : green, .Size = vec2(4)};
		stage.Scene->TryGet<Transform>(entity)->Position = entity == first ? vec3(-1, 0, 0) : vec3(1, 0, 0);
	}
	for (const vec3 from : {vec3(-6, 2, 5), vec3(6, -2, 5), vec3(0, 0, 9), vec3(5, 5, -5)})
	{
		stage.Look(from, {0, 0, 0});
		CHECK_EQ(middle(), pureGreen);
	}
}

TEST_CASE("Meshes hide sprites that are behind them, and transparent ones take their place in the order")
{
	FlatStage stage;
	Material material{.Color = {1, 1, 0, 1}};
	material.IsUnlit = true;
	const Entity wall = stage.Put("Wall", "Cube", material, {0, 0, 0}, vec3(0), {1, 1, 0.1f});
	const Entity sprite = stage.Sprite({0, 0, -1}, {.Color = {0, 0, 1, 1}, .Layer = 5});
	const auto middle = [&] { return At(stage.Draw(), 32, 24); };
	const Color yellow{255, 255, 0, 255}, blue{0, 0, 255, 255};
	CHECK_EQ(middle(), yellow); // A solid thing does not ask for layers.
	stage.Scene->TryGet<Transform>(sprite)->Position.z = 1;
	CHECK_EQ(middle(), blue);

	material.Mode = MaterialMode::Transparent;
	stage.Scene->TryGet<MeshRenderer>(wall)->Materials = {stage.Add("Glass", material)};
	CHECK_EQ(middle(), blue);
	stage.Scene->TryGet<Transform>(sprite)->Position.z = -1;
	CHECK_EQ(middle(), blue); // Its layer is above that of meshes.
	stage.Scene->TryGet<SpriteRenderer>(sprite)->Layer = 0;
	CHECK_EQ(middle(), yellow);
	stage.Scene->TryGet<Transform>(sprite)->Position.z = 1;
	CHECK_EQ(middle(), blue);
	stage.Scene->TryGet<SpriteRenderer>(sprite)->Layer = -1;
	CHECK_EQ(middle(), yellow);
}

TEST_CASE("Colours are mixed by opacity, or added")
{
	FlatStage stage;
	stage.Sprite({0, 0, 0}, {.Color = {0.5f, 0, 0, 1}, .Size = {3, 3}});
	const Entity over = stage.Sprite({0, 0, 1}, {.Color = {0, 0.8f, 0, 0.25f}});
	const auto screen = [](vec3 light)
	{
		Color out{0, 0, 0, 255};
		for (int c = 0; c < 3; c++)
			out[size_t(c)] = uint8_t(std::lround(
				255 * (light[c] <= 0.0031308f ? light[c] * 12.92f : 1.055f * std::pow(light[c], 1 / 2.4f) - 0.055f)));
		return out;
	};
	CHECK(IsNear(At(stage.Draw(), 32, 24), screen({0.375f, 0.2f, 0})));
	stage.Scene->TryGet<SpriteRenderer>(over)->AddsLight = true;
	CHECK(IsNear(At(stage.Draw(), 32, 24), screen({0.5f, 0.2f, 0})));
	// A picture that is half visible, over the same.
	const AssetId half = stage.AddPicture(
		"Half.png", {4, 4}, [](uint32_t, uint32_t) { return Color{255, 188, 0, 128}; },
		R"({"Sheet.PixelsPerMetre": 4})");
	*stage.Scene->TryGet<SpriteRenderer>(over) = {.Texture = half};
	const float share = 128 / 255.0f, green = 0.5029f; // 188 as light.
	CHECK(IsNear(At(stage.Draw(), 32, 24), screen({0.5f * (1 - share) + share, green * share, 0}), 2));
}

TEST_CASE("Lights shine on lit sprites from whichever side they are seen")
{
	FlatStage stage;
	const Entity lamp = stage.Put("Sun", {0, 0, 0});
	stage.Scene->Add<DirectionalLight>(lamp, {.Intensity = 3.14159f, .CastsShadows = false});
	const Entity sprite = stage.Sprite({0, 0, 0}, {.Color = {0.5f, 0.5f, 0.5f, 1}, .IsLit = true});
	const auto light = [&] { return static_cast<int>(At(stage.Draw(), 32, 24)[0]); };
	CHECK_EQ(light(), doctest::Approx(188).epsilon(0.04)); // Half of the light, as a screen shows it.
	stage.Scene->TryGet<Transform>(sprite)->Rotation = FromEulerDegrees({0, 180, 0});
	CHECK_EQ(light(), doctest::Approx(188).epsilon(0.04));
	stage.Scene->TryGet<Transform>(lamp)->Rotation = FromEulerDegrees({0, 180, 0}); // From behind it.
	CHECK_LT(light(), 10);
	stage.Scene->TryGet<SpriteRenderer>(sprite)->IsLit = false;
	CHECK_EQ(light(), doctest::Approx(188).epsilon(0.01));
}

TEST_CASE("The border of a window keeps its size, and tiles are repeated")
{
	FlatStage stage({96, 64}, 16);
	// A blue frame one pixel wide around white, 8 x 8 pixels, half a metre.
	const AssetId window = stage.AddPicture(
		"Window.png", {8, 8},
		[](uint32_t x, uint32_t y) { return x == 0             ? Red
											: x == 7           ? Green
											: y == 0 || y == 7 ? Blue
															   : White; },
		R"({"Filter": "Pixelated", "Sheet.PixelsPerMetre": 16, "Sheet.Border": [1, 1, 1, 1]})");
	const Entity sprite =
		stage.Sprite({0, 0, 0}, {.Texture = window, .Size = {5, 3}, .Fill = SpriteFill::Sliced}); // 80 x 48 pixels.
	auto& renderer = *stage.Scene->TryGet<SpriteRenderer>(sprite);
	Image image = stage.Draw();
	CHECK_EQ(Row(image, 7, 32, 3, 1), ".RW");
	CHECK_EQ(Row(image, 86, 32, 3, 1), "WG.");
	CHECK_EQ(Row(image, 48, 7, 3, 0, 1), ".BW");
	CHECK_EQ(Row(image, 48, 54, 3, 0, 1), "WB.");
	CHECK_EQ(Row(image, 12, 32, 8, 9), "WWWWWWWW");
	renderer.Fill = SpriteFill::Stretched;
	CHECK_EQ(Row(stage.Draw(), 7, 32, 12, 1), ".RRRRRRRRRRW");
	renderer.Fill = SpriteFill::Tiled;
	image = stage.Draw();
	CHECK_EQ(Row(image, 7, 34, 18, 1), ".RWWWWWWGRWWWWWWGR");
	CHECK_EQ(Row(image, 12, 7, 18, 0, 1), ".BWWWWWWBBWWWWWWBB");
	renderer.Size = {0.75f, 3}; // Ends in the middle of one.
	CHECK_EQ(Row(stage.Draw(), 41, 34, 14, 1), ".RWWWWWWGRWWW.");
}

TEST_CASE("Tiles lie beside each other without seams, turned and flipped as they say")
{
	FlatStage stage({128, 96}, 16);
	const AssetId sheet = stage.AddPicture(
		"Tiles.png", {8, 4}, [](uint32_t x, uint32_t y) { return x < 4 ? Quarters(x, y) : White; },
		R"({"Filter": "Pixelated", "Sheet.PixelsPerMetre": 4, "Sheet.CellSize": [4, 4]})");
	TileMap map{.Texture = sheet};
	map.Put({0, 0}, Tile{}.Pack());
	map.Put({1, 0}, Tile{.IsFlippedX = true}.Pack());
	map.Put({2, 0}, Tile{.IsFlippedY = true}.Pack());
	map.Put({-1, 0}, Tile{.IsTurned = true}.Pack());
	map.Put({-2, 0}, Tile{.IsFlippedX = true, .IsTurned = true}.Pack());
	map.Put({0, -1}, 1);
	map.Put({0, 1}, 2); // There is none.
	const Entity entity = stage.Put("Map", {0, 0, 0});
	stage.Scene->Add<TileMap>(entity, map);
	const Image image = stage.Draw();
	const auto cell = [&](int x, int y) // Upper left, upper right, lower left, lower right.
	{
		return Row(image, 64 + x * 16 + 4, 48 - y * 16 - 12, 2, 8) + Row(image, 64 + x * 16 + 4, 48 - y * 16 - 4, 2, 8);
	};
	CHECK_EQ(cell(0, 0), "RGBW");
	CHECK_EQ(cell(1, 0), "GRWB");
	CHECK_EQ(cell(2, 0), "BWRG");
	CHECK_EQ(cell(-1, 0), "GWRB"); // A quarter counter-clockwise: what was right is above.
	CHECK_EQ(cell(-2, 0), "RBGW"); // Flipped first.
	CHECK_EQ(cell(0, -1), "WWWW");
	CHECK_EQ(cell(0, 1).find_first_not_of("Mm"), std::string::npos);
	CHECK_EQ(cell(3, 0), "....");
	CHECK_EQ(cell(1, -1), "....");
	CHECK_EQ(stage.Renderer->Statistics().TileSquares, 3); // Of four, the one below and to the left has nothing in it.
}

TEST_CASE("A large map has no seams anywhere, however it is turned and stretched")
{
	FlatStage stage({200, 160}, 5.3f);
	const AssetId white = stage.AddPicture(
		"White.png", {16, 8}, [](uint32_t x, uint32_t) { return x < 8 ? White : Red; },
		R"({"Sheet.PixelsPerMetre": 8, "Sheet.CellSize": [8, 8]})");
	TileMap map{.Texture = white, .CellSize = {0.73f, 0.61f}, .Color = {1, 1, 1, 0.5f}};
	for (int y = -80; y < 80; y++)
		for (int x = -80; x < 80; x++)
			map.Put({x, y}, 0);
	const Entity entity = stage.Put("Map", {0.123f, -0.087f, 0});
	stage.Scene->Add<TileMap>(entity, map);
	for (const float turn : {0.0f, 17.0f, 45.0f})
	{
		stage.Scene->TryGet<Transform>(entity)->Rotation = FromEulerDegrees({0, 0, turn});
		const Image image = stage.Draw();
		const Color middle = At(image, 100, 80);
		CHECK(
			IsNear(middle, {188, 188, 188, 255}, 2)); // Half of the light, once: where two overlapped it would be more.
		int wrong = 0;
		for (int y = 0; y < 160; y++)
			for (int x = 0; x < 200; x++)
				wrong += At(image, x, y) == middle ? 0 : 1;
		CAPTURE(turn);
		CHECK_EQ(wrong, 0);
	}
}

TEST_CASE("A camera for pixel art shows each pixel as whole ones, wherever it is")
{
	const uvec2 size(101, 60);
	FlatStage stage(size, 16);
	const AssetId picture = stage.AddPicture(
		"Checkered.png", {16, 16}, [](uint32_t x, uint32_t y) { return (x + y) % 2 == 0 ? White : Black; },
		R"({"Filter": "Pixelated", "Sheet.PixelsPerMetre": 16})");
	stage.Sprite({0, 0, 0}, {.Texture = picture, .Size = {20, 20}, .Fill = SpriteFill::Tiled});
	stage.Eye.Lens.Height = 1.7f; // 27 of its pixels, so that they would be 2.2 of the screen's wide.
	stage.Eye.Position = {0.317f, -0.2291f, 5};
	const auto grey = [&]
	{
		const Image image = stage.Draw();
		int count = 0;
		for (int y = 0; y < 60; y++)
			for (int x = 0; x < 101; x++)
				count += At(image, x, y) == White || At(image, x, y) == Black ? 0 : 1;
		return count;
	};
	CHECK_GT(grey(), 500);
	stage.Eye.Lens.PixelsPerMetre = 16;
	CHECK_EQ(grey(), 0);
	const RenderCamera aligned = AlignToPixels(stage.Eye, size);
	CHECK_EQ(aligned.Lens.Height, doctest::Approx(60 / 32.0)); // Two pixels for each.
	CHECK_LT(glm::distance(aligned.Position, stage.Eye.Position), 1 / 32.0f);
	stage.Eye.Position = {-7.77f, 3.1f, 5};
	CHECK_EQ(grey(), 0);
}

TEST_CASE("Tiles move where a clip of the sheet says so")
{
	FlatStage stage;
	const AssetId sheet = stage.AddPicture("Quarters.png", {4, 4}, Quarters,
		R"({"Sheet.CellSize": [2, 2], "Sheet.PixelsPerMetre": 2,
			"Sheet.Clips": [{"Name": "Flow", "Frames": [1, 2, 3], "Rate": 10, "MovesTiles": true}]})");
	const Entity map = stage.Put("Map", {-1.5f, 0, 0});
	TileMap& tiles = stage.Scene->Add<TileMap>(map, {.Texture = sheet});
	for (int x = 0; x < 3; x++)
		tiles.Put({x, 0}, x == 1 ? 1 : 0);
	const auto row = [&] { return Row(stage.Draw(), 16, 16, 3, 16); };
	CHECK_EQ(row(), "RGR");
	tiles.Seconds = 0.15f;
	CHECK_EQ(row(), "RBR");
	tiles.Seconds = 0.25f;
	CHECK_EQ(row(), "RWR");
	tiles.Seconds = 0.35f;
	CHECK_EQ(row(), "RGR");
}

// Both sides work it out on their own, so they are compared at every pixel of scenes in which everything is mixed.
TEST_CASE("What one clicks at is what one sees there")
{
	const uvec2 size(320, 240);
	FlatStage stage(size, 40);
	std::minstd_rand random(17);
	const auto among = [&]<class T>(std::initializer_list<T> values)
	{ return values.begin()[random() % values.size()]; };
	const auto from = [&](float least, float most)
	{ return least + (most - least) * static_cast<float>(random() % 4096) / 4095; };
	std::vector<bool> holes(64);
	for (size_t i = 0; i < holes.size(); i++)
		holes[i] = random() % 3 == 0;
	const AssetId sheet = stage.AddPicture(
		"Holes.png", {16, 16}, [&](uint32_t x, uint32_t y) { return holes[y / 2 * 8 + x / 2] ? None : White; },
		R"({"Filter": "Pixelated", "Sheet.CellSize": [8, 8], "Sheet.PixelsPerMetre": 8, "Sheet.Border": [2, 2, 2, 4]})");

	// By its colour one knows which thing it is.
	std::map<Color, Entity> things;
	const auto nextColor = [&](Entity entity)
	{
		constexpr std::array<float, 5> Levels{0, 0.1f, 0.25f, 0.5f, 1};
		constexpr std::array<uint8_t, 5> Bytes{0, 89, 137, 188, 255};
		const size_t number = things.size() + 1, r = number % 5, g = number / 5 % 5, b = number / 25;
		things[{Bytes[r], Bytes[g], Bytes[b], 255}] = entity;
		return vec4(Levels[r], Levels[g], Levels[b], 1);
	};
	for (int i = 0; i < 90; i++)
	{
		const Entity entity = stage.Put("Sprite", vec3(from(-4, 4), from(-3, 3), among({-1.0f, 0.0f, 0.0f, 2.0f})),
			vec3(0, 0, among({0.0f, 0.0f, 30.0f, 200.0f})), vec3(from(0.5f, 1.5f), from(0.5f, 1.5f), 1));
		stage.Scene->Add<SpriteRenderer>(
			entity, {.Texture = random() % 8 == 0 ? AssetId() : sheet,
						.Frame = static_cast<int>(random() % 4),
						.Color = nextColor(entity),
						.IsFlippedX = random() % 2 == 0,
						.IsFlippedY = random() % 2 == 0,
						.Size = random() % 2 == 0 ? vec2(0) : vec2(from(0.3f, 2.5f), from(0.3f, 2.5f)),
						.Fill = among({SpriteFill::Stretched, SpriteFill::Sliced, SpriteFill::Tiled}),
						.Layer = among({-1, 0, 0, 0, 3}),
						.SortsByHeight = random() % 2 == 0});
	}
	for (int i = 0; i < 6; i++)
	{
		const Entity entity =
			stage.Put("Map", vec3(from(-3, 1), from(-3, 1), among({-1.0f, 0.0f})), vec3(0, 0, i == 0 ? 15.0f : 0.0f));
		TileMap& map = stage.Scene->Add<TileMap>(
			entity, {.Texture = sheet, .Color = nextColor(entity), .Layer = among({-1, 0, 3})});
		for (int cell = 0; cell < 12; cell++)
			map.Put(ivec2(random() % 6, random() % 5) - 1,
				Tile{static_cast<int>(random() % 4), random() % 2 == 0, random() % 2 == 0, random() % 2 == 0}.Pack());
	}
	for (int i = 0; i < 3; i++)
	{
		const vec4 color = nextColor(Entity::None);
		Material material{.Color = color};
		material.IsUnlit = true;
		const Entity cube = stage.Put(("Cube" + std::to_string(i)).c_str(), "Cube", material,
			vec3(from(-3, 3), from(-2, 2), 0.5f), vec3(20, 30, 0), vec3(0.8f));
		for (auto& [_, thing] : things)
			if (thing == Entity::None)
				thing = cube;
	}

	Editor::SceneShapes shapes(stage.Assets);
	const float aspect = static_cast<float>(size.x) / static_cast<float>(size.y);
	const auto compare = [&](const std::string& view)
	{
		const Image image = stage.Draw();
		const RenderScene scene = GatherScene(*stage.Scene, stage.Renderer->Animations());
		std::string wrong;
		int compared = 0, wrongs = 0;
		for (int y = 1; y < static_cast<int>(size.y) - 1; y += 3)
			for (int x = 1; x < static_cast<int>(size.x) - 1; x += 2)
			{
				const Color color = At(image, x, y);
				bool isEven = true; // At an edge the two may lie on different sides of it.
				for (int near = 0; near < 9; near++)
					isEven = isEven && At(image, x + near % 3 - 1, y + near / 3 - 1) == color;
				if (!isEven)
					continue;
				compared++;
				const vec2 place = (vec2(x, y) + 0.5f) / vec2(size);
				const auto hit = shapes.Hit(scene, Editor::RayThrough(stage.Eye, aspect, place), stage.Eye.Rotation);
				const auto seen = things.find(color);
				if ((color != Black && seen == things.end()) ||
					(hit ? hit->Thing : Entity::None) != (seen == things.end() ? Entity::None : seen->second))
					if (wrongs++ < 5)
						wrong += std::format("{},{}: {} {} {} is {}, clicked {}\n", x, y, color[0], color[1], color[2],
							seen == things.end() ? 0 : int(seen->second), hit ? int(hit->Thing) : 0);
			}
		CAPTURE(view);
		CAPTURE(wrong);
		CHECK_EQ(wrongs, 0);
		CHECK_GT(compared, 5000);
	};
	compare("straight on");
	stage.Look({4, 3, 9}, {0, 0, 0}, 50);
	compare("from the side, all of it parallel");
	stage.Eye.Lens.Kind = Projection::Orthographic;
	stage.Eye.Lens.Height = 7;
	compare("from the side, without a perspective");
	stage.Sprite({0.5f, 0.5f, 0.2f}, {.Texture = sheet, .Color = nextColor(Entity::None), .Size = {3, 3}}, {40, 20, 0});
	for (auto& [_, thing] : things)
		if (thing == Entity::None)
			thing = stage.Scene->InOrder().back();
	compare("from the side, one of them leaning");
	stage.Look({-3, -2, 8}, {0, 0, 0}, 50);
	compare("the same with a perspective");
}

TEST_CASE("A small level looks as it was accepted")
{
	const uvec2 size(480, 270);
	FlatStage stage(size, 32);
	stage.Eye.Lens.PixelsPerMetre = 8; // Four pixels of the screen for each.
	stage.Eye.Position = {0.03f, -0.02f, 10};
	stage.SetSky({.Color = vec3(0.13f, 0.3f, 0.55f)});
	const std::map<char, Color> palette{{'.', None}, {'g', {96, 180, 72, 255}}, {'G', {58, 128, 60, 255}},
		{'d', {120, 82, 60, 255}}, {'D', {88, 58, 48, 255}}, {'w', {60, 130, 200, 220}}, {'W', {150, 210, 240, 235}},
		{'k', {30, 28, 40, 255}}, {'s', {240, 196, 150, 255}}, {'r', {200, 60, 60, 255}}, {'b', {60, 80, 170, 255}},
		{'y', {240, 200, 90, 255}}, {'o', {226, 126, 50, 255}}, {'n', {44, 48, 66, 235}}};
	const auto draw = [&](const char* name, const std::vector<std::string>& rows, const char* settings)
	{
		return stage.AddPicture(
			name, uvec2(rows[0].size(), rows.size()), [&](uint32_t x, uint32_t y) { return palette.at(rows[y][x]); },
			settings);
	};
	// Grass, its left end, earth, water in two positions, and a crate.
	const AssetId tiles = draw("Tiles.png",
		{
			"gggggggg.ggggggg"
			"dddDdddd"
			"..WWW...WW....WW"
			"oooooooo",
			"gGggGggggggGgggG"
			"dddddddD"
			"WWwwwWWWwwWWWWww"
			"oDDDDDDo",
			"GgGGgGGGgGGgGGGg"
			"dDdddddd"
			"wwwwwwwwwwwwwwww"
			"oDooooDo",
			"dGddGddGGddGddGd"
			"dddddDdd"
			"wwwwwwwwwwwwwwww"
			"oDooooDo",
			"dddddddddddddddd"
			"dddddddd"
			"wwwwWwwwwwwwwwww"
			"oDooooDo",
			"ddDddddddddDdddd"
			"Dddddddd"
			"wwwwwwwwwWwwwwww"
			"oDooooDo",
			"dddddDdddddddddd"
			"ddddDddd"
			"wwwwwwwwwwwwwwww"
			"oDDDDDDo",
			"dddddddddddddddd"
			"dddddddd"
			"wWwwwwwwwwwwwWww"
			"oooooooo",
		},
		R"({"Filter": "Pixelated", "Sheet.CellSize": [8, 8], "Sheet.PixelsPerMetre": 8,
			"Sheet.Clips": [{"Name": "Water", "Frames": [3, 4], "Rate": 2, "MovesTiles": true}]})");
	const AssetId hero = draw("Hero.png",
		{
			"..kkkk....kkkk..",
			".kssssk..kssssk.",
			".ksksk...ksksk..",
			".kssssk..kssssk.",
			"..krrk....krrk..",
			".srrrrs..srrrrs.",
			"..bbbb....bbbb..",
			"..k..k...k....k.",
		},
		R"({"Filter": "Pixelated", "Sheet.CellSize": [8, 8], "Sheet.PixelsPerMetre": 8, "Sheet.Pivot": [0.5, 0],
			"Sheet.Clips": [{"Name": "Run", "Frames": [0, 1], "Rate": 8}]})");
	const AssetId window = draw("Window.png",
		{
			".yyyyyy.",
			"yknnnnky",
			"ynnnnnny",
			"ynnnnnny",
			"ynnnnnny",
			"ynnnnnny",
			"yknnnnky",
			".yyyyyy.",
		},
		R"({"Filter": "Pixelated", "Sheet.PixelsPerMetre": 8, "Sheet.Border": [3, 3, 3, 3]})");
	const AssetId hills = stage.AddPicture(
		"Hills.png", {64, 24},
		[](uint32_t x, uint32_t y)
		{
			const float angle = static_cast<float>(x) * 6.2831853f / 64;
			return static_cast<float>(y) > 9 + 6 * std::sin(angle) + 2 * std::cos(angle * 3) ? White : None;
		},
		R"({"Filter": "Pixelated", "Sheet.PixelsPerMetre": 8})");
	const AssetId glow = stage.AddPicture("Glow.png", {64, 64},
		[](uint32_t x, uint32_t y)
		{
			const float away = glm::length(vec2(x, y) - 31.5f) / 32;
			return Color{255, 255, 255, static_cast<uint8_t>(255 * std::pow(std::max(1 - away, 0.0f), 2.0f))};
		});

	stage.Sprite({-1, 0.2f, 0},
		{.Texture = hills, .Color = {0.1f, 0.22f, 0.36f, 1}, .Size = {24, 3}, .Fill = SpriteFill::Tiled, .Layer = -2});
	stage.Sprite({1.5f, -0.8f, 0},
		{.Texture = hills, .Color = {0.06f, 0.2f, 0.2f, 1}, .Size = {24, 3}, .Fill = SpriteFill::Tiled, .Layer = -1});
	const auto addMap = [&](const char* name, ivec2 upperLeft, const std::vector<std::string>& rows, int layer)
	{
		TileMap& map = stage.Scene->Add<TileMap>(stage.Put(name, {-8, -4, 0}), {.Texture = tiles, .Layer = layer});
		for (size_t y = 0; y < rows.size(); y++)
			for (size_t x = 0; x < rows[y].size(); x++)
				if (const char letter = rows[y][x]; letter == ')')
					map.Put(upperLeft + ivec2(x, -int(y)), Tile{1, true}.Pack());
				else if (letter != '.')
					map.Put(upperLeft + ivec2(x, -int(y)), letter - '0');
		return &map;
	};
	addMap("Ground", {0, 4},
		{
			"..........1000)..",
			"...55............",
			"00000)......10000",
			"22222........2222",
			"22222........2222",
			"22222222222222222",
		},
		0);
	addMap("Water", {5, 1}, {"33333333", "33333333"}, 1)->Seconds = 0.6f;
	const Entity runner = stage.Sprite({-6.5f, -1, 0}, {.Texture = hero, .Layer = 0});
	stage.Scene->Add<SpriteAnimator>(runner, {.Playing = "Run", .Start = 0.13f});
	stage.Sprite({3.5f, 1, 0}, {.Texture = hero, .IsFlippedX = true});
	stage.Sprite({5.5f, -1, 0}, {.Texture = hero, .IsLit = true});
	const Entity lamp = stage.Put("Lamp", {6.6f, 0.2f, 0.8f});
	stage.Scene->Add<PointLight>(lamp, {.Color = {1, 0.7f, 0.4f}, .Intensity = 4, .Range = 4});
	stage.Sprite({6.6f, 0.2f, 0}, {.Texture = glow, .Color = {1, 0.5f, 0.15f, 1}, .Size = {4, 4}, .AddsLight = true});
	stage.Sprite({-5.2f, 3.2f, 0}, {.Texture = window, .Size = {4, 1.25f}, .Fill = SpriteFill::Sliced, .Layer = 5});
	stage.Sprite({-6.5f, 3.2f, 0}, {.Color = {0.8f, 0.1f, 0.12f, 1}, .Size = {0.75f, 0.5f}, .Layer = 6});
	SpritePlayer(stage.Assets).Advance(*stage.Scene, 0);
	CHECK_EQ(Tests::CheckAgainstReference("FlatLevel", stage.Draw(), stage.WithTextures()), "");
}

TEST_CASE("What is selected has a line around what is visible of it")
{
	FlatStage stage({96, 64}, 16);
	const AssetId disc = stage.AddPicture(
		"Disc.png", {32, 32}, [](uint32_t x, uint32_t y)
		{ return glm::length(vec2(x, y) - vec2(15.5f)) < 8 ? White : None; }, R"({"Sheet.PixelsPerMetre": 16})");
	const Entity sprite = stage.Sprite({0, 0, 0}, {.Texture = disc});
	RenderView view{.Eye = stage.Eye, .Dither = false};
	view.Overlay.MainOutlined = {sprite};
	const Result<Image> image =
		stage.Renderer->Picture(GatherScene(*stage.Scene, stage.Renderer->Animations()), view, stage.Size);
	REQUIRE(image);
	CHECK_EQ(stage.Errors(), 0);
	CHECK_EQ(At(*image, 48, 32), White);
	CHECK_GT(At(*image, 48, 32 - 9)[2], 200); // Blue, just above the disc.
	CHECK_LT(At(*image, 48, 32 - 9)[0], 150);
	CHECK_EQ(At(*image, 48, 32 - 13), Black); // Nothing where only the picture ends.
	CHECK_EQ(At(*image, 48, 32 - 16), Black);
}

TEST_SUITE_END();
