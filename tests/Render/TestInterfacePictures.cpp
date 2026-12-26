// The interface inside a game as it is drawn. What the editor's own window looks like is in TestInterface.cpp.
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/Image.h"
#include "Engine/Interface/InterfaceLayout.h"
#include "Engine/Reflect/Value.h"
#include "Render/ReferenceImage.h"
#include "Render/Stage.h"

#include <doctest/doctest.h>

#include <chrono>
#include <format>
#include <functional>

using namespace Engine;
using Tests::Stage;

TEST_SUITE_BEGIN("InterfacePictures");

namespace
{

using Color = std::array<uint8_t, 4>;
constexpr vec4 White(1), Black(0, 0, 0, 1);

struct Sheet : Stage
{
	explicit Sheet(vec2 size = vec2(64, 48), vec3 behind = vec3(0))
	{
		SetSky({.Color = behind});
		Scene->Add<PostEffects>(
			Put("Effects", {0, 0, 0}), {.Tone = Tonemapper::None, .Bloom = 0, .Occlusion = 0, .AntiAliasing = false});
		Top = Scene->Create("Canvas");
		Scene->Add(Top, Canvas{.Size = size});
	}
	template <class... Components>
	Entity Draw(const Box& box, Entity parent, const Components&... components)
	{
		const Entity entity = Scene->Create("Box", parent);
		Scene->Add(entity, box);
		(Scene->Add(entity, components), ...);
		return entity;
	}
	Image Seen(uvec2 size)
	{
		const InterfaceLayout layout = LayOut(*Scene, Assets.Kept<TextBook>(), vec2(size));
		Result<Image> image = Renderer->Picture(GatherScene(*Scene, Renderer->Animations()),
			RenderView{.Eye = Eye, .Interface = &layout, .Dither = false}, size);
		REQUIRE_MESSAGE(image.IsOk(), image.GetError().Describe());
		CHECK_EQ(Errors(), 0u);
		return image.Take();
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
		AnyValue values = Assets.ReadValues(id).Take();
		REQUIRE(SetFields(values.GetType(), values.Data(), *ReadJson(settings), "Texture").IsOk());
		REQUIRE(Assets.WriteValues(id, values).IsOk());
		return id;
	}

	Entity Top;
};

int Red(const Image& image, uint32_t x, uint32_t y)
{
	return image.At(x, y)[0];
}

} // namespace

TEST_CASE("Areas lie on whole pixels, and colours are what they are")
{
	Sheet sheet;
	const vec4 half(0.2140f, 0.2140f, 0.2140f, 1); // 127.5 of 255 on a screen.
	sheet.Draw({.Position = {4, 4}, .Size = {8, 8}}, sheet.Top, Picture{.Color = half});
	sheet.Draw({.Position = {12, 4}, .Size = {8, 8}}, sheet.Top, Picture{.Color = {1, 1, 1, 0.5f}});
	Image image = sheet.Seen({64, 48});
	CHECK(std::abs(Red(image, 4, 4) - 128) <= 1);
	CHECK(std::abs(Red(image, 11, 11) - 128) <= 1);
	// Half of white is as bright as that, because it is mixed in the screen's numbers.
	CHECK(std::abs(Red(image, 12, 4) - 128) <= 1);
	CHECK_EQ(Red(image, 3, 4), 0);
	CHECK_EQ(Red(image, 20, 4), 0);
	CHECK_EQ(Red(image, 4, 3), 0);
	CHECK_EQ(Red(image, 4, 12), 0);
	// Where its edges are not on whole pixels they are moved there, and there is no gap between the two.
	image = sheet.Seen({83, 62});
	for (uint32_t x = 6; x < 25; x++)
	{
		CAPTURE(x);
		const int red = Red(image, x, 8);
		CHECK((std::abs(red - 128) <= 1));
	}
	CHECK_EQ(Red(image, 4, 8), 0);
	CHECK_EQ(Red(image, 26, 8), 0);
}

TEST_CASE("The colour of a Canvas covers the whole picture, below what lies on it and over Canvases below")
{
	Sheet sheet;
	const auto isAll = [&](const Image& image, int red) // Also in the room at both sides of what it was made for.
	{
		for (const uvec2 at : {uvec2(0, 0), uvec2(95, 0), uvec2(48, 24), uvec2(0, 47), uvec2(95, 47)})
		{
			CAPTURE(at.x);
			CAPTURE(at.y);
			CHECK((std::abs(Red(image, at.x, at.y) - red) <= 1));
		}
	};
	sheet.Scene->TryGet<Canvas>(sheet.Top)->Color = {0.2140f, 0.2140f, 0.2140f, 1};
	isAll(sheet.Seen({96, 48}), 128); // There is nothing on it.

	sheet.Draw({.Position = {4, 4}, .Size = {8, 8}}, sheet.Top, Picture{.Color = White});
	Image image = sheet.Seen({96, 48});
	isAll(image, 128);
	CHECK_EQ(Red(image, 4, 4), 255);
	CHECK_EQ(Red(image, 11, 11), 255);
	CHECK((std::abs(Red(image, 12, 11) - 128) <= 1));

	const Entity below = sheet.Scene->Create("Below");
	sheet.Scene->Add(below, Canvas{.Size = {48, 48}, .Color = White, .Layer = -1});
	sheet.Draw({.Position = {20, 4}, .Size = {8, 8}}, below, Picture{.Color = Black});
	sheet.Scene->TryGet<Canvas>(sheet.Top)->Color = {0, 0, 0, 0.5f};
	image = sheet.Seen({96, 48});
	isAll(image, 128); // Half of it over white.
	CHECK_EQ(Red(image, 5, 5), 255);
	CHECK_EQ(Red(image, 24, 8), 0);
	sheet.Scene->TryGet<Canvas>(sheet.Top)->Color.a = 0;
	isAll(sheet.Seen({96, 48}), 255);
}

TEST_CASE("A stroke lies inside, across or outside the edge, and what is not filled is seen through")
{
	const auto check = [](PictureBorder place, uint32_t first, uint32_t last) // Which columns are lit at the left.
	{
		CAPTURE(int(place));
		Sheet sheet;
		sheet.Draw({.Position = {20, 16}, .Size = {24, 16}}, sheet.Top,
			Picture{.IsFilled = false, .Color = White, .Border = 4, .BorderColor = White, .BorderPlace = place});
		const Image image = sheet.Seen({64, 48});
		for (uint32_t x = 10; x < 32; x++)
		{
			CAPTURE(x);
			const int red = Red(image, x, 24);
			CHECK((x >= first && x <= last ? red > 250 : red < 5));
		}
		// Above and below as well.
		CHECK(Red(image, 32, first - 4) > 250);
		CHECK(Red(image, 32, first - 5) < 5);
	};
	check(PictureBorder::Inside, 20, 23);
	check(PictureBorder::Middle, 18, 21);
	check(PictureBorder::Outside, 16, 19);
}

TEST_CASE("A stroke outside covers nothing of what it is around, and a corner goes on around it")
{
	Sheet sheet({64, 64});
	sheet.Draw({.Position = {16, 16}, .Size = {32, 32}}, sheet.Top,
		Picture{.Color = {0.2140f, 0.2140f, 0.2140f, 1},
			.Radius = 8,
			.Border = 6,
			.BorderColor = White,
			.BorderPlace = PictureBorder::Outside});
	const Image image = sheet.Seen({64, 64});
	CHECK(std::abs(Red(image, 17, 32) - 128) <= 2);
	CHECK(std::abs(Red(image, 32, 32) - 128) <= 2);
	CHECK(Red(image, 12, 32) > 250);
	CHECK(Red(image, 11, 11) < 5);   // Its outer corner is round, with 14 of them:
	CHECK(Red(image, 16, 16) > 250); // 3.3 from the inner one,
	CHECK(Red(image, 14, 14) > 200); // and 6 further out it ends.
}

TEST_CASE("A shadow can be larger than what throws it, and fall into it")
{
	const auto outside = [](float spread, uint32_t x)
	{
		Sheet sheet({64, 64});
		sheet.Draw({.Position = {24, 24}, .Size = {16, 16}}, sheet.Top,
			Picture{
				.Color = Black, .Shadow = 1, .ShadowOffset = vec2(0), .ShadowSpread = spread, .ShadowColor = White});
		return Red(sheet.Seen({64, 64}), x, 32);
	};
	CHECK(outside(0, 20) < 10);
	CHECK(outside(6, 20) > 240);
	CHECK(outside(6, 15) < 10);

	Sheet sheet({64, 64});
	const Entity box = sheet.Draw({.Position = {16, 16}, .Size = {32, 32}}, sheet.Top,
		Picture{.Color = White, .InnerShadow = 6, .InnerShadowOffset = vec2(0), .InnerShadowColor = Black});
	Image image = sheet.Seen({64, 64});
	CHECK(Red(image, 16, 32) < 160);
	CHECK(Red(image, 16, 32) == doctest::Approx(Red(image, 47, 32)).epsilon(0.03));
	CHECK(Red(image, 20, 32) > Red(image, 16, 32) + 20);
	CHECK(Red(image, 32, 32) > 250);
	CHECK(Red(image, 14, 32) < 5); // Nothing of it is outside.
	sheet.Scene->TryGet<Picture>(box)->InnerShadowOffset = {5, 0};
	image = sheet.Seen({64, 64});
	CHECK(Red(image, 18, 32) < Red(image, 45, 32) - 60); // It falls to the right.
}

TEST_CASE("Something thin is always there")
{
	Sheet sheet;
	sheet.Draw({.Position = {4, 10}, .Size = {40, 0.1f}}, sheet.Top, Picture());
	sheet.Draw({.Position = {4, 20}, .Size = {20, 20}}, sheet.Top, Picture{.Color = vec4(0), .Border = 0.1f});
	const Image image = sheet.Seen({64, 48});
	CHECK_EQ(Red(image, 20, 10), 255);
	CHECK_EQ(Red(image, 20, 11), 0);
	CHECK_EQ(Red(image, 4, 30), 255);
	CHECK_EQ(Red(image, 5, 30), 0);
	CHECK_EQ(Red(image, 23, 30), 255);
	CHECK_EQ(Red(image, 24, 30), 0);
}

TEST_CASE("A part of it, from every side")
{
	const auto share = [](PicturePart from, float part)
	{
		Sheet sheet({40, 40});
		sheet.Draw({.Size = {40, 40}}, sheet.Top, Picture{.Part = part, .PartFrom = from});
		const Image image = sheet.Seen({40, 40});
		float sum = 0;
		for (uint32_t y = 0; y < 40; y++)
			for (uint32_t x = 0; x < 40; x++)
				sum += float(Red(image, x, y)) / 255 / 1600;
		return std::tuple(sum, Red(image, 5, 20), Red(image, 35, 20), Red(image, 20, 5), Red(image, 20, 35));
	};
	for (const PicturePart from : {PicturePart::FromLeft, PicturePart::FromRight, PicturePart::FromTop,
			 PicturePart::FromBottom, PicturePart::Around})
		for (const float part : {0.0f, 0.125f, 0.25f, 0.5f, 0.75f, 0.9f, 1.0f})
		{
			CAPTURE(int(from));
			CAPTURE(part);
			CHECK(std::get<0>(share(from, part)) == doctest::Approx(part).epsilon(0.01)); // By symmetry also around.
		}
	using Seen = std::array<int, 4>;
	const auto sides = [&](PicturePart from)
	{
		const auto [sum, left, right, top, bottom] = share(from, 0.25f);
		return Seen{left, right, top, bottom};
	};
	CHECK_EQ(sides(PicturePart::FromLeft), Seen{255, 0, 0, 0});
	CHECK_EQ(sides(PicturePart::FromRight), Seen{0, 255, 0, 0});
	CHECK_EQ(sides(PicturePart::FromTop), Seen{0, 0, 255, 0});
	CHECK_EQ(sides(PicturePart::FromBottom), Seen{0, 0, 0, 255});
}

TEST_CASE("Pixels of a texture arrive as they are, stretched, tiled and with their borders kept")
{
	Sheet sheet;
	// A red frame around green, with one blue pixel in the upper left corner.
	const AssetId frame = sheet.AddPicture(
		"Frame.png", {8, 8},
		[](uint32_t x, uint32_t y)
		{
			if (x == 0 && y == 0)
				return Color{0, 0, 255, 255};
			return x < 2 || y < 2 || x > 5 || y > 5 ? Color{200, 40, 40, 255} : Color{40, 200, 40, 255};
		},
		R"({"Filter": "Pixelated", "Sheet": {"Frames": [{"Size": [8, 8], "Border": [2, 2, 2, 2]}]}})");
	sheet.Draw({.Position = {1, 1}, .Size = {8, 8}}, sheet.Top, Picture{.Texture = frame});
	sheet.Draw(
		{.Position = {10, 1}, .Size = {24, 12}}, sheet.Top, Picture{.Texture = frame, .Fill = SpriteFill::Sliced});
	sheet.Draw(
		{.Position = {40, 1}, .Size = {16, 16}}, sheet.Top, Picture{.Texture = frame, .Fill = SpriteFill::Tiled});
	sheet.Draw({.Position = {10, 20}, .Size = {24, 24}}, sheet.Top,
		Picture{.Texture = frame, .Fill = SpriteFill::Sliced, .PixelSize = 2});
	const Image image = sheet.Seen({64, 48});
	const auto at = [&](uint32_t x, uint32_t y)
	{
		const uint8_t* pixel = image.At(x, y);
		return pixel[2] > 200 ? 'b' : pixel[0] > 150 ? 'r' : pixel[1] > 150 ? 'g' : '.';
	};
	const auto row = [&](uint32_t y, uint32_t from, uint32_t to)
	{
		std::string out;
		for (uint32_t x = from; x < to; x++)
			out += at(x, y);
		return out;
	};
	CHECK_EQ(row(1, 0, 10), ".brrrrrrr.");
	CHECK_EQ(row(4, 0, 10), ".rrggggrr.");
	CHECK_EQ(row(1, 9, 35), ".brrrrrrrrrrrrrrrrrrrrrrr.");
	CHECK_EQ(row(6, 9, 35), ".rrggggggggggggggggggggrr.");
	CHECK_EQ(row(11, 9, 35), ".rrrrrrrrrrrrrrrrrrrrrrrr.");
	CHECK_EQ(row(12, 9, 35), ".rrrrrrrrrrrrrrrrrrrrrrrr.");
	CHECK_EQ(row(1, 39, 57), ".brrrrrrrbrrrrrrr.");
	CHECK_EQ(row(12, 39, 57), ".rrggggrrrrggggrr.");
	CHECK_EQ(row(20, 9, 35), ".bbrrrrrrrrrrrrrrrrrrrrrr.");
	CHECK_EQ(row(30, 9, 35), ".rrrrggggggggggggggggrrrr.");
}

TEST_CASE("What is outside of a box that clips is not drawn, also when it is turned or round")
{
	Sheet sheet({100, 100});
	const Entity window = sheet.Draw({.Position = {20, 20}, .Size = {40, 40}, .Clips = true}, sheet.Top);
	sheet.Draw({.Position = {-20, 10}, .Size = {200, 10}}, window, Picture());
	const Entity round = sheet.Draw(
		{.Position = {60, 60}, .Size = {30, 30}, .Clips = true}, sheet.Top, Picture{.Color = vec4(0), .Radius = 15});
	sheet.Draw({.Size = {30, 30}}, round, Picture());
	Image image = sheet.Seen({100, 100});
	CHECK_EQ(Red(image, 19, 35), 0);
	CHECK_EQ(Red(image, 20, 35), 255);
	CHECK_EQ(Red(image, 59, 35), 255);
	CHECK_EQ(Red(image, 60, 35), 0);
	CHECK_EQ(Red(image, 75, 75), 255);
	CHECK_EQ(Red(image, 61, 61), 0);
	sheet.Scene->TryGet<Box>(window)->Turn = 45;
	image = sheet.Seen({100, 100});
	CHECK_EQ(Red(image, 21, 21), 0); // Where its corner was before.
	CHECK_EQ(Red(image, 44, 37), 255);
	CHECK_EQ(Red(image, 60, 53), 0); // There its edge is now.
}

TEST_CASE("Letters are as sharp as they can be, wherever the text lies")
{
	Sheet sheet({200, 50});
	const Entity text =
		sheet.Draw({.Position = {10, 5}, .Size = {180, 40}}, sheet.Top, Label{.Text = "HIL", .Size = 32});
	const auto sharpness = [&](vec2 at) // How much of the beam of an H is as bright as can be.
	{
		sheet.Scene->TryGet<Box>(text)->Position = at;
		const Image image = sheet.Seen({200, 50});
		int white = 0, grey = 0;
		for (uint32_t y = 0; y < 50; y++)
			for (uint32_t x = 0; x < 200; x++)
				(Red(image, x, y) > 250 ? white : grey) += Red(image, x, y) > 4;
		return float(white) / float(white + grey);
	};
	const float best = sharpness({10, 5});
	CHECK(best > 0.5f);
	for (const float shift : {0.2f, 0.5f, 0.7f})
	{
		CHECK(sharpness({10, 5 + shift}) == doctest::Approx(best)); // Lines stand on whole pixels.
		CHECK(sharpness({10 + shift, 5}) > best * 0.7f);
	}
}

TEST_CASE("A lot of letters in many sizes, and those that nobody needs any more")
{
	Sheet sheet({400, 300});
	const Entity text = sheet.Draw({.Size = {400, 300}, .Clips = true}, sheet.Top,
		Label{.Text = "Whoever goes down here", .Size = 32, .Wraps = true});
	const Image before = sheet.Seen({400, 300});
	for (int i = 0; i < 150; i++) // Together about three times as much as is kept.
	{
		sheet.Scene->TryGet<Label>(text)->Size = 200 + float(i);
		sheet.Seen({400, 300});
	}
	sheet.Scene->TryGet<Label>(text)->Size = 32;
	CHECK(sheet.Seen({400, 300}).Pixels == before.Pixels);
}

TEST_CASE("Panels, bars and texts look right")
{
	Sheet sheet({960, 540}, vec3(0.05f, 0.09f, 0.14f));
	const auto rgb = [](int hex, float opacity = 1)
	{
		const auto light = [&](int shift)
		{
			const float value = float(hex >> shift & 255) / 255;
			return value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
		};
		return vec4(light(16), light(8), light(0), opacity);
	};
	// A window with a title, a text that wraps, and two buttons, one of which is chosen.
	const Entity window =
		sheet.Draw({.Anchor = BoxAnchor::Middle, .Position = {-190, 0}, .Size = {440, 380}}, sheet.Top,
			Picture{.Color = rgb(0x1b2430, 0.92f),
				.Gradient = PictureGradient::Down,
				.SecondColor = rgb(0x10161e, 0.92f),
				.Radius = 18,
				.Border = 2,
				.BorderColor = rgb(0x4a6072),
				.Shadow = 40,
				.ShadowOffset = {0, 16},
				.ShadowColor = {0, 0, 0, 0.6f}});
	sheet.Draw({.Anchor = BoxAnchor::TopEdge, .Position = {0, 26}, .Size = {0, 48}}, window,
		Label{.Text = "The Lower Vault",
			.Font = BuiltInFont("Inter SemiBold"),
			.Size = 34,
			.Color = rgb(0xf2e6c8),
			.Align = TextAlign::Middle});
	sheet.Draw({.Anchor = BoxAnchor::TopEdge, .Position = {0, 88}, .Size = {0, 150}, .Left = 34, .Right = 34}, window,
		Label{.Text = "Whoever goes down here should have a lamp with them, and somebody who knows they went.",
			.Size = 20,
			.Color = rgb(0xb9c6d2),
			.Wraps = true,
			.LineHeight = 1.45f});
	const Entity row = sheet.Draw({.Anchor = BoxAnchor::Bottom, .Position = {0, -30}, .Fits = BoxFit::Both}, window,
		Stack{.Direction = StackDirection::Row, .Gap = 16});
	for (const bool isChosen : {true, false})
	{
		const Entity button = sheet.Draw({.Size = {170, 52}, .Fits = BoxFit::Nothing}, row,
			Picture{.Color = isChosen ? rgb(0xc88b2e) : rgb(0x2c3a48),
				.Gradient = PictureGradient::Down,
				.SecondColor = isChosen ? rgb(0x9a641b) : rgb(0x222e3a),
				.Radius = 10,
				.Border = 1.5f,
				.BorderColor = isChosen ? rgb(0xffd896) : rgb(0x4a6072),
				.Shadow = isChosen ? 24.0f : 0.0f,
				.ShadowOffset = vec2(0),
				.ShadowColor = rgb(0xffa93a, 0.55f)});
		sheet.Draw({.Anchor = BoxAnchor::Everything}, button,
			Label{.Text = isChosen ? "Go down" : "Not yet",
				.Size = 22,
				.Align = TextAlign::Middle,
				.Place = TextPlace::Middle});
	}
	// Bars.
	const Entity column =
		sheet.Draw({.Anchor = BoxAnchor::TopRight, .Position = {-40, 80}, .Size = {380, 0}, .Fits = BoxFit::Height},
			sheet.Top, Stack{.Gap = 18, .Align = StackAlign::Stretched});
	for (const auto& [part, color] :
		{std::pair(0.72f, 0xc0392b), std::pair(0.4f, 0x2e86c1), std::pair(0.03f, 0x27ae60)})
	{
		const Entity bar = sheet.Draw({.Size = {0, 26}}, column, Picture{.Color = rgb(0x0a0e13, 0.8f), .Radius = 13});
		sheet.Draw({.Anchor = BoxAnchor::Everything, .Left = 3, .Top = 3, .Right = 3, .Bottom = 3}, bar,
			Picture{.Color = rgb(color),
				.Gradient = PictureGradient::Right,
				.SecondColor = rgb(0xffffff, 0.9f),
				.Radius = 10,
				.Part = part});
	}
	// Numbers over whatever is there, a coin that recharges, and something turned.
	sheet.Draw({.Anchor = BoxAnchor::Right, .Position = {-40, 10}, .Size = {380, 70}}, sheet.Top,
		Label{.Text = "12 480",
			.Font = BuiltInFont("Inter SemiBold"),
			.Size = 60,
			.Color = rgb(0xffe08a),
			.Align = TextAlign::Right,
			.HasEvenDigits = true,
			.Outline = 4,
			.OutlineColor = rgb(0x3a2408),
			.ShadowOffset = {0, 5}});
	const Entity coin =
		sheet.Draw({.Anchor = BoxAnchor::BottomRight, .Position = {-330, -60}, .Size = {90, 90}}, sheet.Top,
			Picture{.Color = rgb(0xffe9a8),
				.Gradient = PictureGradient::Outward,
				.SecondColor = rgb(0xc98a1b),
				.Radius = 100,
				.Border = 4,
				.BorderColor = rgb(0x7a4e0a)});
	sheet.Draw({.Anchor = BoxAnchor::Everything}, coin,
		Picture{.Color = {0, 0, 0, 0.6f}, .Radius = 100, .Part = 0.35f, .PartFrom = PicturePart::Around});
	const Entity sign = sheet.Draw(
		{.Anchor = BoxAnchor::BottomRight, .Position = {-70, -70}, .Size = {190, 60}, .Turn = -12}, sheet.Top,
		Picture{.Color = rgb(0xe8dcc0),
			.Radius = 6,
			.Border = 2,
			.BorderColor = rgb(0x6b5a3a),
			.Shadow = 14,
			.ShadowOffset = {4, 8}});
	sheet.Draw({.Anchor = BoxAnchor::Everything}, sign,
		Label{.Text = "Déjà vu!",
			.Size = 30,
			.Color = rgb(0x3b2f1c),
			.Align = TextAlign::Middle,
			.Place = TextPlace::Middle});

	const auto check = [&](const char* name, uvec2 size)
	{ CHECK_EQ(Tests::CheckAgainstReference(name, sheet.Seen(size), sheet.WithTextures()), ""); };
	check("InterfacePanels", {960, 540});
	// The same on a small screen, and on a high one, where nothing may be cut off.
	check("InterfacePanelsSmall", {480, 270});
	check("InterfacePanelsHigh", {540, 600});
}

TEST_CASE("Strokes and effects look right")
{
	Sheet sheet({960, 540}, vec3(0.05f, 0.09f, 0.14f));
	const vec4 blue(0.045f, 0.16f, 0.42f, 1), light(0.35f, 0.62f, 1, 1), gold(1, 0.62f, 0.12f, 1);
	const auto draw = [&](int column, int row, Picture picture)
	{
		picture.Color = picture.Color == White ? blue : picture.Color;
		picture.Radius = row == 2 ? 100.0f : 14.0f;
		sheet.Draw(
			{.Position = {50 + column * 225, 50 + row * 165}, .Size = {row == 2 ? 110 : 180, 110}}, sheet.Top, picture);
	};
	for (int i = 0; i < 3; i++)
		draw(i, 0, {.Border = 8, .BorderColor = {light.r, light.g, light.b, 0.6f}, .BorderPlace = PictureBorder(i)});
	draw(3, 0, {.IsFilled = false, .Border = 3, .BorderColor = White, .Shadow = 18, .ShadowOffset = {0, 8}});
	draw(0, 1, {.Shadow = 24, .ShadowOffset = {0, 12}, .ShadowColor = {0, 0, 0, 0.8f}});
	draw(1, 1, {.Shadow = 26, .ShadowOffset = {0, 0}, .ShadowSpread = 6, .ShadowColor = gold});
	draw(2, 1, {.InnerShadow = 22, .InnerShadowOffset = {0, 8}, .InnerShadowColor = {0, 0, 0, 0.8f}});
	draw(3, 1,
		{.Color = gold,
			.Gradient = PictureGradient::Down,
			.SecondColor = {0.6f, 0.16f, 0.02f, 1},
			.Border = 3,
			.BorderColor = White,
			.BorderPlace = PictureBorder::Outside,
			.Shadow = 14,
			.ShadowOffset = {0, 10},
			.ShadowSpread = -4,
			.InnerShadow = 10,
			.InnerShadowOffset = {0, -5},
			.InnerShadowColor = {1, 0.9f, 0.5f, 0.8f}});
	draw(0, 2, {.Border = 10, .BorderColor = light, .BorderPlace = PictureBorder::Middle});
	draw(1, 2, {.Shadow = 20, .ShadowOffset = {0, 0}, .ShadowSpread = 10, .ShadowColor = light});
	draw(2, 2, {.InnerShadow = 30, .InnerShadowOffset = {0, 0}, .InnerShadowColor = light});
	draw(3, 2, {.IsFilled = false, .InnerShadow = 16, .InnerShadowOffset = {6, 6}, .InnerShadowColor = gold});
	CHECK_EQ(Tests::CheckAgainstReference("InterfaceEffects", sheet.Seen({960, 540}), sheet.WithTextures()), "");
}

TEST_SUITE_END();
