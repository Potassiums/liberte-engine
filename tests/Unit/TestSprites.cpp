#include "Engine/Animation/SpriteAnimator.h"
#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Core/Image.h"
#include "Engine/Game/EngineTypes.h"
#include "Engine/Reflect/Value.h"
#include "Engine/Render/SpriteComponents.h"
#include "Engine/Render/SpriteShape.h"
#include "Engine/World/World.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

#include <random>

using namespace Engine;

TEST_SUITE_BEGIN("Sprites");

namespace
{

// Of characters, a pixel each: a space is nothing.
Image Draw(const std::vector<std::string>& rows)
{
	Image image(static_cast<uint32_t>(rows[0].size()), static_cast<uint32_t>(rows.size()));
	for (uint32_t y = 0; y < image.Height; y++)
		for (uint32_t x = 0; x < image.Width; x++)
			image.At(x, y)[3] = rows[y][x] == ' ' ? 0 : 255;
	return image;
}

std::string Describe(const std::vector<SpriteFrame>& frames)
{
	std::string out;
	for (const SpriteFrame& frame : frames)
		out += std::format("{},{} {}x{}; ", frame.At.x, frame.At.y, frame.Size.x, frame.Size.y);
	return out;
}

std::string ProblemOf(const char* sheet)
{
	const Result<SpriteSheet> read = FromJson<SpriteSheet>(*ReadJson(sheet), "Sheet");
	return read ? "" : read.GetError().Message;
}

} // namespace

TEST_CASE("A picture without settings is one frame, and cells are counted row by row")
{
	SpriteSheet sheet;
	CHECK_EQ(sheet.CountFrames({40, 30}), 1);
	CHECK_EQ(sheet.FrameAt(0, {40, 30})->Size, vec2(40, 30));
	CHECK_FALSE(sheet.FrameAt(1, {40, 30}));
	CHECK_FALSE(sheet.FrameAt(-1, {40, 30}));

	sheet.CellSize = {16, 8};
	CHECK_EQ(sheet.Cells({40, 30}), uvec2(2, 3)); // What is left over at the right and below is none.
	CHECK_EQ(sheet.CountFrames({40, 30}), 6);
	CHECK_EQ(sheet.FrameAt(3, {40, 30})->At, vec2(16, 8));
	CHECK_FALSE(sheet.FrameAt(6, {40, 30}));

	sheet.Margin = {1, 2};
	sheet.Spacing = {3, 1};
	CHECK_EQ(sheet.Cells({36, 28}), uvec2(2, 3)); // 1 + 16 + 3 + 16, and 2 + 8 + 1 + 8 + 1 + 8.
	CHECK_EQ(sheet.Cells({35, 27}), uvec2(1, 2));
	CHECK_EQ(sheet.FrameAt(3, {36, 28})->At, vec2(20, 11));
	CHECK_EQ(sheet.CountFrames({8, 8}), 0); // Smaller than one cell.
	CHECK_FALSE(sheet.FrameAt(0, {8, 8}));

	// Frames of their own take the place of cells.
	sheet.Frames = {{.Name = "Hat", .At = {5, 5}, .Size = {10, 4}}, {.Name = "Sword", .At = {30, 0}, .Size = {11, 20}}};
	CHECK_EQ(sheet.CountFrames({40, 30}), 2);
	CHECK_EQ(sheet.FrameAt(0, {40, 30})->Name, "Hat");
	CHECK_FALSE(sheet.FrameAt(1, {40, 30})); // Reaches out of the picture.
	CHECK(sheet.FrameAt(1, {41, 30}));
}

TEST_CASE("What makes no sense in a sheet is refused with the reason")
{
	CHECK_EQ(ProblemOf(R"({"CellSize": [16, 16], "Border": [4, 4, 4, 4]})"), "");
	CHECK(ProblemOf(R"({"CellSize": [16, 0]})").find("needs a width and a height") != std::string::npos);
	CHECK(ProblemOf(R"({"CellSize": [16.5, 16]})").find("whole pixels") != std::string::npos);
	CHECK(ProblemOf(R"({"CellSize": [16, 16], "Border": [9, 0, 9, 0]})").find("larger than it: 16 x 16") !=
		  std::string::npos);
	CHECK(
		ProblemOf(R"({"Clips": [{"Name": "Run", "Frames": []}]})").find("\"Run\" has no Frames") != std::string::npos);
	CHECK(ProblemOf(R"({"Clips": [{"Name": "Run", "Frames": [0]}, {"Name": "Run", "Frames": [1]}]})")
			  .find("two clips are named \"Run\"") != std::string::npos);
	CHECK_FALSE(ProblemOf(R"({"PixelsPerMetre": 0})").empty());
	CHECK_EQ(ProblemOf(R"({"TileShapes": [{"Frames": [1, 2], "Points": []}, {"Frames": [3], "Points": [[0, 0], [8, 0],
		[8, 8]]}]})"),
		"");
	CHECK(ProblemOf(R"({"TileShapes": [{"Frames": [1, 2]}, {"Frames": [2]}]})").find("gives the frame 2 two shapes") !=
		  std::string::npos);
	CHECK(ProblemOf(R"({"TileShapes": [{"Frames": [0], "Points": [[0, 0], [8, 0], [2, 2], [0, 8]]}]})")
			  .find("has a dent at 2, 2") != std::string::npos);
}

TEST_CASE("Frames are found by the nothing around them, in the order in which one reads")
{
	const Image picture = Draw({
		"      ##   ",
		" ##   ##  #",
		" ##       #",
		"          #",
		"           ",
		"####     . ",
		"#  #    ###",
		"####    ###",
	});
	CHECK_EQ(Describe(*FindFrames(picture, 0, 1)), "1,1 2x2; 6,0 2x2; 10,1 1x3; 0,5 4x3; 8,5 3x3; ");
	// Small things are left out, but not what is only thin.
	CHECK_EQ(Describe(*FindFrames(picture, 0, 3)), "10,1 1x3; 0,5 4x3; 8,5 3x3; ");
	// Two pixels lie between the first two of the upper row and the third.
	CHECK_EQ(Describe(*FindFrames(picture, 2, 1)), "0,0 11x8; ");
	CHECK_EQ(FindFrames(Draw({"   ", "   "}), 1, 1).GetError().Message, "has nothing in it that is 1 pixels large");
	CHECK_EQ(FindFrames(Draw({"##", "##"}), 1, 1).GetError().Message,
		"has no transparent pixels, so nothing in it tells where a frame ends. Sheet.CellSize cuts it into cells of "
		"one "
		"size");
	// What lies inside another one is part of it.
	CHECK_EQ(Describe(*FindFrames(Draw({"#####", "#   #", "# # #", "#   #", "#####"}), 0, 1)), "0,0 5x5; ");
}

TEST_CASE("Cells of a map lie anywhere, and the same map is the same file")
{
	TileMap map;
	CHECK(map.IsEmpty());
	CHECK_EQ(map.At({3, -7}), Tile::Nothing);
	for (const ivec2 cell :
		{ivec2(0, 0), ivec2(-1, -1), ivec2(15, 16), ivec2(-17, 5), ivec2(-16, 5), ivec2(1000, -1000)})
	{
		map.Put(cell, 7);
		CHECK_EQ(map.At(cell), 7);
		CHECK_EQ(map.At(cell + ivec2(1, 0)), Tile::Nothing);
	}
	CHECK_EQ(map.Chunks.size(), 6);
	CHECK_EQ(map.Extent().first, ivec2(-17, -1000));
	CHECK_EQ(map.Extent().second, ivec2(1000, 16));
	map.Put({1000, -1000}, Tile::Nothing);
	map.Put({5000, 0}, Tile::Nothing); // Makes no chunk for nothing.
	map.DropEmpty();
	CHECK_EQ(map.Chunks.size(), 5);

	TileMap other;
	for (const ivec2 cell : {ivec2(-17, 5), ivec2(15, 16), ivec2(-1, -1), ivec2(-16, 5), ivec2(0, 0)})
		other.Put(cell, 7);
	other.DropEmpty();
	CHECK_EQ(WriteJson(ToJson(map)), WriteJson(ToJson(other)));

	const Tile tile{.Frame = 1234, .IsFlippedX = true, .IsTurned = true};
	const Tile back = Tile::Unpack(tile.Pack());
	CHECK_EQ(back.Frame, 1234);
	CHECK(back.IsFlippedX);
	CHECK_FALSE(back.IsFlippedY);
	CHECK(back.IsTurned);

	Json json = ToJson(map);
	const Result<TileMap> read = FromJson<TileMap>(json, "TileMap");
	REQUIRE(read);
	CHECK_EQ(read->At({-17, 5}), 7);
	TileMap twice = map;
	twice.Chunks.push_back(twice.Chunks[0]);
	CHECK_FALSE(FromJson<TileMap>(ToJson(twice), "TileMap"));
	twice = map;
	twice.Chunks[0].Tiles.pop_back();
	CHECK_FALSE(FromJson<TileMap>(ToJson(twice), "TileMap"));
}

TEST_CASE("What covers what is sorted the same for few and for many")
{
	// By the rule itself, in the words of docs/2D.md.
	const auto isBelow = [](const CoverPlace& a, const CoverPlace& b)
	{
		if (a.Layer != b.Layer)
			return a.Layer < b.Layer;
		if (a.Depth != b.Depth)
			return a.Depth > b.Depth;
		if (a.SortsByHeight != b.SortsByHeight)
			return b.SortsByHeight;
		if (a.SortsByHeight && a.Height != b.Height)
			return a.Height > b.Height;
		return a.Rank < b.Rank;
	};
	std::minstd_rand random(5);
	const auto among = [&](std::initializer_list<float> values) { return values.begin()[random() % values.size()]; };
	for (const uint32_t count : {0u, 1u, 40u, 511u, 512u, 5000u})
	{
		std::vector<CoverPlace> places(count);
		std::vector<CoverKey> keys, spare;
		for (uint32_t i = 0; i < count; i++)
		{
			places[i] = {.Layer = static_cast<int>(among({-300, -1, 0, 0, 1, 7})),
				.Depth = among({-1000, -0.5f, 0, 0.25f, 2, 5000}),
				.Height = among({-70, -0.5f, 0, 1, 1.5f, 300}),
				.SortsByHeight = random() % 2 == 0,
				.Rank = i};
			keys.push_back(KeyOf(places[i]));
		}
		SortKeys(keys, spare);
		std::ranges::stable_sort(places, isBelow);
		bool isSame = keys.size() == places.size();
		for (size_t i = 0; isSame && i < keys.size(); i++)
			isSame = keys[i].Rank() == places[i].Rank;
		CAPTURE(count);
		CHECK(isSame);
	}
	// Less than half a millimetre is no difference, and nothing breaks the order however far away it is.
	CHECK_EQ(KeyOf({.Depth = 10}).First, KeyOf({.Depth = 10.0003f}).First);
	CHECK_GT(KeyOf({.Depth = 1e20f}).First, KeyOf({.Layer = -1, .Depth = -1e20f}).First);
	CHECK_GT(KeyOf({.Layer = 99999}).First, KeyOf({.Layer = 32766, .Depth = -1e20f}).First);
}

TEST_CASE("Clips are played, looped and followed by others, by time and not by steps")
{
	Tests::TemporaryFolder folder;
	Image picture(40, 10);
	REQUIRE(SavePng(folder / "Hero.png", picture));
	AssetDatabase assets;
	assets.Open(folder.Path());
	const AssetId hero = assets.FindFile("Hero.png")->Id;
	const auto cut = [&](const char* sheet)
	{
		AnyValue settings = assets.ReadValues(hero).Take();
		static_cast<TextureSettings*>(settings.Data())->Sheet = *FromJson<SpriteSheet>(*ReadJson(sheet), "Sheet");
		REQUIRE(assets.WriteValues(hero, settings).IsOk());
	};
	cut(R"({"CellSize": [10, 10], "Clips": [{"Name": "Run", "Frames": [0, 1, 2], "Rate": 10},
		{"Name": "Jump", "Frames": [3, 2], "Rate": 10, "Loops": false, "Next": "Run"},
		{"Name": "Die", "Frames": [1, 3], "Rate": 10, "Loops": false}]})");

	ComponentRegistry components;
	AddEngineComponents(components);
	World world(components);
	const Entity entity = world.Create("Hero");
	world.Add<SpriteRenderer>(entity, {.Texture = hero});
	world.Add<SpriteAnimator>(entity, {.Playing = "Run"});
	SpritePlayer player(assets);
	const auto show = [&](int steps, float seconds = 0.05f)
	{
		std::string frames;
		for (int i = 0; i < steps; i++)
		{
			player.Advance(world, seconds);
			frames += std::to_string(world.TryGet<SpriteRenderer>(entity)->Frame);
		}
		return frames;
	};
	const auto animator = [&]() -> SpriteAnimator& { return *world.TryGet<SpriteAnimator>(entity); };
	CHECK_EQ(show(9), "001122001");
	animator().Playing = "Jump";
	CHECK_EQ(show(8), "33220011"); // Each for as long as it should be, over the change as well.
	CHECK_EQ(animator().Playing, "Run");
	CHECK_FALSE(animator().HasEnded);
	animator().Play("Run");
	CHECK_EQ(show(2), "00");
	animator().Speed = 0;
	CHECK_EQ(show(3), "000");
	animator().Speed = 2;
	animator().Playing = "Die";
	CHECK_EQ(show(5), "13333");
	CHECK(animator().HasEnded);
	animator().Playing = "Fly"; // There is none: it stays as it is.
	CHECK_EQ(show(2), "33");
	animator().Speed = 1;
	animator().Playing = "Run";
	CHECK_EQ(show(1), "0");
	CHECK_FALSE(animator().HasEnded);
	// For hours, at other steps than the clip's.
	const std::string longTime = show(600'000, 1.0f / 60);
	CHECK_EQ(std::ranges::count(longTime, '1'), doctest::Approx(200'000).epsilon(0.001));

	// Begun somewhere in the middle, but only the first time.
	const Entity torch = world.Create("Torch");
	world.Add<SpriteRenderer>(torch, {.Texture = hero});
	world.Add<SpriteAnimator>(torch, {.Playing = "Run", .Start = 0.1f});
	player.Advance(world, 0.05f);
	CHECK_EQ(world.TryGet<SpriteRenderer>(torch)->Frame, 1);
	world.TryGet<SpriteAnimator>(torch)->Playing = "Die";
	player.Advance(world, 0.05f);
	CHECK_EQ(world.TryGet<SpriteRenderer>(torch)->Frame, 1);

	// A chain that leads back to itself faster than the steps go must come to an end.
	cut(R"({"CellSize": [10, 10], "Clips": [{"Name": "Die", "Frames": [2], "Rate": 1000, "Loops": false, "Next": "Die"}]})");
	player.Advance(world, 5);
	CHECK_EQ(world.TryGet<SpriteRenderer>(torch)->Frame, 2);
}

TEST_SUITE_END();
