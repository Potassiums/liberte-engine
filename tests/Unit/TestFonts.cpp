#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/File.h"
#include "Engine/Interface/GlyphPicture.h"
#include "Engine/Interface/TextLines.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

#include <chrono>
#include <format>
#include <random>

using namespace Engine;

TEST_SUITE_BEGIN("Fonts");

namespace
{

std::vector<std::byte> InterBytes()
{
	Result<std::vector<std::byte>> bytes = ReadFile(PathFromUtf8(TESTS_FOLDER) / "../engine/Fonts/Inter-Regular.ttf");
	REQUIRE(bytes);
	return bytes.Take();
}

std::shared_ptr<const Font> Inter()
{
	static const auto s_Font = std::make_shared<const Font>(Font::Parse(InterBytes()).Take());
	return s_Font;
}

float Share(const GlyphPicture& picture) // Pixels that are covered, in all.
{
	float sum = 0;
	for (const uint8_t pixel : picture.Pixels)
		sum += float(pixel) / 255;
	return sum;
}

// A made up letter: a rectangle, in sizes of the letters, with y downwards.
std::vector<GlyphCurve> Rectangle(vec2 low, vec2 high, bool isHole = false)
{
	std::vector<vec2> corners = {low, {high.x, low.y}, high, {low.x, high.y}};
	if (isHole)
		std::ranges::reverse(corners);
	std::vector<GlyphCurve> curves;
	for (size_t i = 0; i < 4; i++)
		curves.push_back({corners[i], (corners[i] + corners[(i + 1) % 4]) / 2.0f, corners[(i + 1) % 4], true});
	return curves;
}

std::vector<std::string> LinesOf(std::string_view text, float width, const TextLook& look = {})
{
	const TextLines lines = SetText(text, look, {Inter()}, width);
	std::vector<std::string> out;
	for (const TextLine& line : lines.Lines)
	{
		std::string& words = out.emplace_back();
		if (line.Count > 0)
		{
			const uint32_t first = lines.Glyphs[line.First].Byte, last = lines.Glyphs[line.First + line.Count - 1].Byte;
			words = std::string(text.substr(first, last - first + 1));
		}
	}
	return out;
}

} // namespace

TEST_CASE("What a font says about its letters")
{
	const Font& font = *Inter();
	CHECK_EQ(font.Name(), "Inter Regular");
	CHECK(font.GlyphCount() > 2000);
	CHECK(font.Ascent() == doctest::Approx(0.96875f));
	CHECK(font.Descent() == doctest::Approx(0.2412f).epsilon(0.01));
	CHECK(font.CapHeight() == doctest::Approx(0.727f).epsilon(0.01));
	CHECK(font.GlyphOf(U'A') != 0);
	CHECK(font.GlyphOf(U'A') != font.GlyphOf(U'B'));
	CHECK(font.GlyphOf(U'é') != 0);
	CHECK(font.GlyphOf(U'Ж') != 0);
	CHECK_EQ(font.GlyphOf(0x4e2d), 0u); // Chinese it has not.
	CHECK(font.AdvanceOf(font.GlyphOf(U'W')) > font.AdvanceOf(font.GlyphOf(U'i')) * 2);
	CHECK(font.OutlineOf(font.GlyphOf(U' ')).empty());
	CHECK(font.DigitAdvance() >= font.AdvanceOf(font.GlyphOf(U'1')));

	// Letters that lean towards each other come closer.
	const auto pair = [&](char32_t left, char32_t right)
	{ return font.KerningOf(font.GlyphOf(left), font.GlyphOf(right)); };
	CHECK(pair(U'A', U'V') < -0.02f);
	CHECK(pair(U'T', U'o') < -0.02f);
	CHECK_EQ(pair(U'H', U'H'), 0.0f);
}

TEST_CASE("An outline is closed, and one that is put together of others too")
{
	const Font& font = *Inter();
	for (const char32_t character : {U'H', U'o', U'g', U'%', U'é', U'Å', U'ﬁ'})
	{
		const std::vector<GlyphCurve> curves = font.OutlineOf(font.GlyphOf(character));
		CAPTURE(uint32_t(character));
		REQUIRE_FALSE(curves.empty());
		vec2 begin = curves[0].From;
		for (size_t i = 0; i < curves.size(); i++)
		{
			if (curves[i].To == begin) // Here one of its parts ends.
			{
				if (i + 1 < curves.size())
					begin = curves[i + 1].From;
				continue;
			}
			REQUIRE(i + 1 < curves.size());
			REQUIRE_EQ(curves[i].To, curves[i + 1].From);
		}
	}
	// What an é has more than an e is above it.
	CHECK(font.OutlineOf(font.GlyphOf(U'é')).size() > font.OutlineOf(font.GlyphOf(U'e')).size());
}

TEST_CASE("How much of a pixel lies inside")
{
	// 2.5 pixels wide and 1 high, beginning a quarter into a pixel.
	const GlyphPicture plain = DrawGlyph(Rectangle({0.025f, -0.1f}, {0.275f, 0}), 10);
	CHECK_EQ(plain.Corner, ivec2(0, -1));
	CHECK_EQ(plain.Size, uvec2(3, 1));
	CHECK_EQ(plain.Pixels, std::vector<uint8_t>{191, 255, 191});
	// Moved by a part of a pixel.
	const GlyphPicture shifted = DrawGlyph(Rectangle({0.025f, -0.1f}, {0.275f, 0}), 10, vec2(0.75f, 0));
	CHECK_EQ(shifted.Corner, ivec2(1, -1));
	CHECK_EQ(shifted.Pixels, std::vector<uint8_t>{255, 255, 128});

	std::vector<GlyphCurve> frame = Rectangle({0, 0}, {1, 1});
	const std::vector<GlyphCurve> hole = Rectangle({0.25f, 0.25f}, {0.75f, 0.75f}, true);
	frame.insert(frame.end(), hole.begin(), hole.end());
	const GlyphPicture framed = DrawGlyph(frame, 40);
	CHECK(Share(framed) == doctest::Approx(1600 - 400).epsilon(0.001));
	CHECK_EQ(framed.Pixels[20 * 40 + 20], 0);
	CHECK_EQ(framed.Pixels[5 * 40 + 5], 255);
	// Two that lie over each other are not twice as much.
	std::vector<GlyphCurve> both = Rectangle({0, 0}, {0.6f, 1});
	const std::vector<GlyphCurve> other = Rectangle({0.4f, 0}, {1, 1});
	both.insert(both.end(), other.begin(), other.end());
	CHECK(Share(DrawGlyph(both, 40)) == doctest::Approx(1600).epsilon(0.001));

	// A line around it: five pixels wide, with round corners.
	const GlyphPicture outlined = DrawGlyph(Rectangle({0, 0}, {1, 1}), 40, vec2(0), 5);
	CHECK(Share(outlined) == doctest::Approx(1600 + 4 * 200 + 3.14159 * 25).epsilon(0.003));

	CHECK_EQ(DrawGlyph({}, 40).Size, uvec2(0));
	CHECK_EQ(DrawGlyph(Rectangle({0, 0}, {1, 1}), 0).Size, uvec2(0));
	// Of a letter that nobody can see as a whole there is what fits.
	CHECK(DrawGlyph(Rectangle({0, 0}, {1, 1}), 1e9f).Size.x <= 8192);
}

TEST_CASE("A round letter has the area of its outline at every size")
{
	const Font& font = *Inter();
	const std::vector<GlyphCurve> curves = font.OutlineOf(font.GlyphOf(U'o'));
	const float large = Share(DrawGlyph(curves, 400)) / (400 * 400);
	for (const float size : {9.0f, 16.0f, 33.3f, 120.0f})
		CHECK(Share(DrawGlyph(curves, size, vec2(0.3f, 0))) / (size * size) == doctest::Approx(large).epsilon(0.02));
}

TEST_CASE("Whatever is wrong with a font, it is told")
{
	const auto problem = [](std::vector<std::byte> bytes)
	{
		const Result<Font> font = Font::Parse(std::move(bytes));
		return font ? std::string() : font.GetError().Message;
	};
	const auto named = [&](std::string_view first)
	{
		std::vector<std::byte> bytes(200);
		std::ranges::transform(first, bytes.begin(), [](char letter) { return std::byte(letter); });
		return problem(std::move(bytes));
	};
	CHECK_EQ(problem({}), "is no TrueType font");
	CHECK_EQ(named("abcd"), "is no TrueType font");
	CHECK(named("OTTO").find("Take the font as .ttf") != std::string::npos);
	CHECK(named("ttcf").find("is a collection") != std::string::npos);
	CHECK(named("wOF2").find("web pages") != std::string::npos);
	CHECK(named(std::string_view("\0\1\0\0", 4)).find("is damaged") != std::string::npos);
}

// A file from anywhere may not crash the program nor hold it up.
TEST_CASE("Damaged fonts are read without harm")
{
	const std::vector<std::byte> whole = InterBytes();
	std::mt19937 random(7);
	const auto use = [](std::vector<std::byte> bytes)
	{
		const Result<Font> font = Font::Parse(std::move(bytes));
		if (!font)
			return false;
		size_t curves = 0;
		for (uint32_t glyph = 0; glyph < std::min(font->GlyphCount(), 60u); glyph++)
		{
			const std::vector<GlyphCurve> outline = font->OutlineOf(glyph * 37 % font->GlyphCount());
			curves += outline.size();
			static_cast<void>(font->KerningOf(glyph, glyph * 7 + 3));
		}
		// They consist of less than all of its points together, however often one names another.
		CHECK(curves < 60 * 21000);
		return true;
	};
	const auto begun = std::chrono::steady_clock::now();
	int good = 0, all = 0;
	for (const size_t length :
		{size_t(3), size_t(12), size_t(100), size_t(300), size_t(5000), whole.size() / 2, whole.size() - 1})
	{
		good += use({whole.begin(), whole.begin() + static_cast<ptrdiff_t>(length)});
		all++;
	}
	const auto place = [&](size_t below) { return std::uniform_int_distribution<size_t>(0, below - 1)(random); };
	for (int i = 0; i < 60; i++)
	{
		std::vector<std::byte> bytes = whole;
		// In the first ones the tables' places and heads, later anything.
		for (int j = 0; j < (i < 30 ? 4 : 400); j++)
			bytes[place(i < 30 ? 400 : bytes.size())] = std::byte(place(256));
		good += use(std::move(bytes));
		all++;
	}
	CHECK(good > 0);
	CHECK(good < all);
	CHECK(std::chrono::steady_clock::now() - begun < std::chrono::seconds(60));
}

TEST_CASE("Lines of a text")
{
	const TextLook look{.Size = 100, .LineHeight = 1.5f};
	const TextLines one = SetText("Hello", look, {Inter()});
	REQUIRE_EQ(one.Lines.size(), 1u);
	CHECK_EQ(one.Glyphs.size(), 5u);
	CHECK_EQ(one.Size.y, 150.0f);
	CHECK(one.Size.x == doctest::Approx(238).epsilon(0.03));
	// The letters stand in the middle of the height of their line.
	const float baseline = one.Lines[0].Baseline;
	CHECK(baseline - Inter()->Ascent() * 100 == doctest::Approx(150 - baseline - Inter()->Descent() * 100));

	CHECK_EQ(SetText("", look, {Inter()}).Size, vec2(0, 150)); // As high as a line, so that a field keeps its place.
	CHECK_EQ(SetText("A\nB\n", look, {Inter()}).Lines.size(), 3u);
	CHECK_EQ(SetText("A\r\nB", look, {Inter()}).Glyphs.size(), 2u);
	// Not all letters count: spaces at the end of a line are not seen.
	CHECK_EQ(SetText("Hello   ", look, {Inter()}).Size.x, one.Size.x);
	CHECK(SetText("   Hello", look, {Inter()}).Size.x > one.Size.x);
	// Which character of the text it is.
	const TextLines two = SetText("é b", look, {Inter()});
	CHECK_EQ(two.Glyphs[1].Byte, 3u);

	CHECK_EQ(SetText("\xff\xc3", look, {Inter()}).Glyphs.size(), 2u); // No UTF-8, but something is seen.
	CHECK_EQ(SetText(std::string(100000, 'a'), look, {Inter()}).Glyphs.size(), s_LongestText);
}

TEST_CASE("Where lines are broken")
{
	const TextLook look{.Size = 20};
	const float width = SetText("The quick", look, {Inter()}).Size.x;
	using Words = std::vector<std::string>;
	CHECK_EQ(LinesOf("The quick red fox", width, look), Words{"The quick", "red fox"});
	CHECK_EQ(LinesOf("The quick red fox", width - 1, look), Words{"The", "quick red", "fox"});
	CHECK_EQ(LinesOf("The quick\nbrown", 1000, look), Words{"The quick", "brown"});
	CHECK_EQ(LinesOf("The quick\n\nbrown", 1000, look), Words{"The quick", "", "brown"});
	CHECK_EQ(LinesOf("well-made", SetText("well-ma", look, {Inter()}).Size.x, look), Words{"well-", "made"});
	// A word that is too long for a line is broken where it has to be, and there is always at least one letter.
	CHECK_EQ(LinesOf("Hippopotamus", SetText("Hippo", look, {Inter()}).Size.x + 1, look)[0], "Hippo");
	CHECK_EQ(LinesOf("abc", 1, look), Words{"a", "b", "c"});
	// Spaces that hold two words together.
	CHECK_EQ(LinesOf("a 100\u00a0km", SetText("a 100 k.", look, {Inter()}).Size.x, look), Words{"a", "100\u00a0km"});
	// Chinese has no spaces.
	CHECK_EQ(LinesOf("中文中文", 1, look).size(), 4u);

	// The size of a text does not decide where it breaks: twice as large in twice the room is the same.
	const std::string text = "Whoever goes down here should have a lamp with them, and somebody who knows they went.";
	for (const float room : {120.0f, 200.0f, 333.0f})
		CHECK_EQ(LinesOf(text, room, {.Size = 20}), LinesOf(text, room * 2, {.Size = 40}));
}

TEST_CASE("Letters closer together, farther apart, and digits of one width")
{
	const auto wide = [](std::string_view text, const TextLook& look) { return SetText(text, look, {Inter()}).Size.x; };
	CHECK(wide("AVAVAV", {.Size = 100}) < wide("A", {.Size = 100}) * 3 + wide("V", {.Size = 100}) * 3 - 20);
	CHECK(wide("Hello", {.Size = 100, .Spacing = 10}) == doctest::Approx(wide("Hello", {.Size = 100}) + 4 * 10));
	CHECK_NE(wide("1111", {.Size = 100}), wide("8888", {.Size = 100}));
	CHECK(wide("1111", {.Size = 100, .HasEvenDigits = true}) ==
		  doctest::Approx(wide("8888", {.Size = 100, .HasEvenDigits = true})));
}

TEST_CASE("Fonts and texts are remembered, and a font that cannot be read is Inter")
{
	Tests::TemporaryFolder folder;
	const std::vector<std::byte> bytes = InterBytes();
	REQUIRE(WriteFile(folder / "Fonts/Good.ttf", bytes));
	REQUIRE(WriteTextFile(folder / "Fonts/Bad.ttf", "OTTO and nothing else"));
	AssetDatabase assets;
	assets.Open(folder.Path());
	const AssetId good = assets.FindFile("Fonts/Good.ttf")->Id, bad = assets.FindFile("Fonts/Bad.ttf")->Id;
	CHECK_EQ(assets.Find(good)->Kind, "Font");

	TextBook& book = assets.Kept<TextBook>();
	const std::shared_ptr<const Font> inter = book.FontOf({});
	CHECK_EQ(inter->Name(), "Inter Regular");
	CHECK_EQ(book.FontOf(BuiltInFont("Inter SemiBold"))->Name(), "Inter SemiBold");
	CHECK_NE(book.FontOf(good), inter);
	CHECK_EQ(book.FontOf(bad), inter);
	CHECK_EQ(book.FontOf(bad), inter);

	Label label{.Text = "Some words that go on", .Size = 20};
	const auto lines = book.Get(label, 100);
	CHECK_EQ(lines->Lines.size(), 1u);     // It does not wrap.
	CHECK_EQ(book.Get(label, 300), lines); // So its width does not matter.
	label.Wraps = true;
	CHECK_EQ(book.Get(label, 100)->Lines.size(), 3u);
	CHECK_NE(book.Get(label, 300), book.Get(label, 100));
	label.Font = good;
	CHECK_EQ(book.Get(label, 100)->Fonts.size(), 2u); // What it does not have is taken from Inter.
	for (int i = 0; i < 20000; i++)                   // A number that counts.
	{
		label.Text = std::to_string(i);
		REQUIRE_EQ(book.Get(label, 300)->Glyphs.size(), label.Text.size());
	}
}

TEST_CASE("How long text takes" * doctest::skip())
{
	const Font& font = *Inter();
	const std::string text = "Whoever goes down here should have a lamp with them, and somebody who knows they went.";
	const auto measure = [](const char* what, int times, auto&& run)
	{
		const auto begun = std::chrono::steady_clock::now();
		for (int i = 0; i < times; i++)
			run(i);
		const double each =
			std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - begun).count() / times;
		MESSAGE(std::format("{}: {:.2f} us", what, each));
	};
	measure(
		"86 letters into lines", 2000, [&](int) { static_cast<void>(SetText(text, {.Size = 20}, {Inter()}, 300)); });
	for (const float size : {16.0f, 48.0f, 200.0f})
	{
		measure(std::format("a letter of {} pixels", size).c_str(), 1000,
			[&](int i) { static_cast<void>(DrawGlyph(font.OutlineOf(font.GlyphOf(U'a' + i % 26)), size)); });
		measure(std::format("with an outline of {}", size / 16).c_str(), 300, [&](int i)
			{ static_cast<void>(DrawGlyph(font.OutlineOf(font.GlyphOf(U'a' + i % 26)), size, vec2(0), size / 16)); });
	}
}

TEST_SUITE_END();
