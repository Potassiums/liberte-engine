// What is seen before the editor is there: the splash screen.
#include "Editor/SessionFixture.h"
#include "Editor/Window/Start/LoadingScreen.h"
#include "Editor/Window/Start/SplashMotion.h"
#include "Editor/Window/Start/SplashScreen.h"
#include "Engine/Core/File.h"

#include "TemporaryFolder.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <thread>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

Image Plain(uvec2 size, glm::u8vec4 color)
{
	Image image(size.x, size.y);
	for (uint32_t y = 0; y < size.y; y++)
		for (uint32_t x = 0; x < size.x; x++)
			for (int c = 0; c < 4; c++)
				image.At(x, y)[c] = color[c];
	return image;
}

// In place of the artwork: grey, with lines that are everywhere, so that a place tells what was drawn there.
Ui::SplashLayers MakeLayers(uint32_t scale = 1)
{
	const uvec2 size = Ui::s_SplashSize * scale;
	return {.Ground = Plain(size, {100, 100, 100, 255}),
		.Wireframe = Plain(size, {0, 200, 0, 255}),
		.WireframeLight = Plain(size, {0, 0, 0, 0}),
		.EyeGlow = Plain(uvec2(384, 288) * scale, {0, 0, 200, 255})};
}

glm::u8vec3 At(const Image& image, uint32_t x, uint32_t y)
{
	const uint8_t* pixel = image.At(x, y);
	return {pixel[0], pixel[1], pixel[2]};
}

// As they are delivered, beside the program.
std::filesystem::path Pictures()
{
	return PathFromUtf8(EDITOR_PROGRAM).parent_path() / "Resources/Start";
}

bool GoesWithin(const Ui::SplashScreen& screen, std::chrono::milliseconds most)
{
	const auto end = std::chrono::steady_clock::now() + most;
	while (!screen.IsOver() && std::chrono::steady_clock::now() < end)
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	return screen.IsOver();
}

constexpr glm::u8vec3 s_Ground{100, 100, 100}, s_Line{0, 200, 0};

} // namespace

TEST_SUITE_BEGIN("Start");

TEST_CASE("The wireframe grows out of the eye as far as the editor has come")
{
	Ui::SplashPicture picture(MakeLayers(), "");
	for (const float share : {0.0f, 0.5f, 0.9f})
	{
		CAPTURE(share);
		const uint32_t radius = uint32_t(45 + 345 * share), eye = 685;
		const Image& image = picture.Draw({.Share = share});
		CHECK(At(image, eye, 240) == s_Line);
		CHECK(At(image, eye - radius + 25, 240) == s_Line); // Its edge is soft within 22 points.
		CHECK(At(image, eye - radius + 10, 240) != s_Line);
		CHECK(At(image, eye - radius + 10, 240) != s_Ground);
		CHECK(At(image, eye - radius - 2, 240) == s_Ground);
	}
	// Once everything is there nothing is left out, however far away it is.
	CHECK(At(picture.Draw({.Share = 1}), 300, 20) == s_Line);
}

TEST_CASE("Where the lines are being drawn they shine")
{
	Ui::SplashLayers layers = MakeLayers();
	layers.Wireframe = Plain(Ui::s_SplashSize, {0, 0, 0, 0});
	layers.WireframeLight = Plain(Ui::s_SplashSize, {0, 200, 0, 255});
	Ui::SplashPicture picture(std::move(layers), "");
	const Image& image = picture.Draw({.Share = 0.5f}); // As far as 217.5 points.
	CHECK(At(image, 685 - 198, 240)[1] > 190);
	CHECK(At(image, 685 - 100, 240) == s_Ground);
	CHECK(At(image, 685 - 220, 240) == s_Ground);
	CHECK(At(picture.Draw({.Share = 1}), 685 - 198, 240) == s_Ground);
}

TEST_CASE("The eye lights up when everything is there")
{
	Ui::SplashLayers layers = MakeLayers();
	layers.Wireframe = layers.WireframeLight = {};
	Ui::SplashPicture picture(std::move(layers), "");
	CHECK(At(picture.Draw({.Share = 1}), 685, 240) == s_Ground);
	const int half = At(picture.Draw({.Share = 1, .Glow = 0.5f}), 685, 240)[2];
	const Image& whole = picture.Draw({.Share = 1, .Glow = 1});
	CHECK(At(whole, 685, 240) == glm::u8vec3(100, 100, 222)); // 255 - 155 * 55 / 255.
	CHECK(half > 150);
	CHECK(half < 170);
	CHECK(At(whole, 493, 240) == s_Ground);
	CHECK(At(whole, 685, 385) == s_Ground);
}

TEST_CASE("How far it has come is seen at the lower edge")
{
	for (const uint32_t scale : {1u, 2u})
	{
		CAPTURE(scale);
		Ui::SplashPicture picture(MakeLayers(scale), "");
		const Image& image = picture.Draw({.Share = 0.25f});
		const uint32_t last = image.Height - 1;
		CHECK(At(image, 240 * scale - 1, last) == glm::u8vec3(0x4F, 0xE3, 0xF7));
		CHECK(At(image, 240 * scale + 1, last)[1] < 80);
		CHECK(At(image, 0, image.Height - 4 * scale) == glm::u8vec3(0x4F, 0xE3, 0xF7));
		CHECK(At(image, 900 * scale, image.Height - 4 * scale - 1) == s_Ground);
	}
}

TEST_CASE("Words stay where they can be read, however long they are")
{
	Ui::SplashPicture picture(MakeLayers(), "Version 1");
	const Image without = picture.Draw({});
	const auto widthOf = [&](const Ui::SplashMoment& moment)
	{
		const Image& with = picture.Draw(moment);
		uint32_t right = 0;
		for (uint32_t y = 440; y < 520; y++)
			for (uint32_t x = 0; x < with.Width; x++)
				if (At(with, x, y) != At(without, x, y))
				{
					CHECK(x >= 37);
					right = std::max(right, x);
				}
		return right;
	};
	CHECK(widthOf({}) == 0);
	const uint32_t scene = widthOf({.Step = "Opening the scene"});
	CHECK(scene > 200); // The longest there is.
	CHECK(scene <= 218);
	CHECK(widthOf({.Count = "Das große Gewölbe unter der Stadt am späten Abend"}) <= 218);
	CHECK(widthOf({.Count = std::string(400, 'W')}) <= 218);
	CHECK(widthOf({.Count = "\xC3"}) <= 218); // Cut in the middle of a letter.
}

TEST_CASE("A number that counts up does not tremble")
{
	Result<std::vector<std::byte>> bytes =
		ReadFile(std::filesystem::path(TESTS_FOLDER) / "../editor/Fonts/Inter-Medium.ttf");
	REQUIRE(bytes);
	const Ui::Lettering font(std::span(reinterpret_cast<const unsigned char*>(bytes->data()), bytes->size()));
	const Ui::Lettering::Look usual{.Size = 17}, equal{.Size = 17, .HasEqualFigures = true};
	CHECK(font.WidthOf("1,111", usual) < font.WidthOf("8,888", usual));
	CHECK(font.WidthOf("1,111 of 3,870", equal) == doctest::Approx(font.WidthOf("2,048 of 3,870", equal)));
	CHECK(font.WidthOf("Loading", {.Size = 34}) == doctest::Approx(2 * font.WidthOf("Loading", {.Size = 17})));
}

TEST_CASE("The splash screen does without what is not read yet")
{
	Ui::SplashLayers all = MakeLayers();
	Ui::SplashPicture picture(
		{.Ground = std::move(all.Ground), .Wireframe = {}, .WireframeLight = {}, .EyeGlow = {}}, "");
	CHECK(At(picture.Draw({.Share = 1, .Glow = 1}), 685, 240) == s_Ground);
	picture.Add(std::move(all));
	CHECK(At(picture.Draw({.Share = 1}), 685, 240) == s_Line);
	// Lines of another size are none of this picture.
	picture.Add({.Ground = {}, .Wireframe = Plain({10, 10}, {}), .WireframeLight = Plain({10, 10}, {}), .EyeGlow = {}});
	CHECK(At(picture.Draw({.Share = 1}), 685, 240) == s_Ground);
}

TEST_CASE("The splash screen falls apart in small squares, from the right to the left")
{
	Ui::SplashPicture picture(MakeLayers(), "");
	const Ui::SplashMoment whole{.Step = "Ready", .Share = 1, .Glow = 1};
	const auto draw = [&](float gone)
	{
		Ui::SplashMoment moment = whole;
		moment.Gone = gone;
		return picture.Draw(moment);
	};
	const auto seenIn = [](const Image& image, uint32_t from, uint32_t to)
	{
		size_t seen = 0;
		for (uint32_t y = 0; y < image.Height; y++)
			for (uint32_t x = from; x < to; x++)
				seen += image.At(x, y)[3] > 0;
		return seen;
	};
	const Image before = draw(0);
	// Only its corners are round.
	CHECK(before.At(0, 0)[3] == 0);
	CHECK(before.At(959, 539)[3] == 0);
	CHECK(before.At(0, 8)[3] == 255);
	CHECK(before.At(8, 0)[3] == 255);
	CHECK(before.At(480, 270)[3] == 255);
	size_t last = seenIn(before, 0, 960);
	CHECK(last > 960 * 540 - 100);
	for (float gone = 0.1f; gone < 0.95f; gone += 0.1f)
	{
		CAPTURE(gone);
		const size_t seen = seenIn(draw(gone), 0, 960);
		CHECK(seen < last);
		last = seen;
	}
	const Image half = draw(0.5f);
	CHECK(seenIn(half, 860, 960) == 0);
	CHECK(seenIn(half, 400, 500) > seenIn(half, 600, 700));
	bool isSame = true; // Where it has not come to yet.
	for (uint32_t y = 0; y < half.Height; y++)
		for (uint32_t x = 0; x < 100; x++)
			isSame = isSame && std::equal(half.At(x, y), half.At(x, y) + 4, before.At(x, y));
	CHECK(isSame);
	CHECK(seenIn(draw(1), 0, 960) == 0);
	CHECK(draw(0).Pixels == before.Pixels);
}

TEST_CASE("The splash screen says what the editor is doing")
{
	Ui::SplashMotion motion;
	const auto check = [&](const LoadProgress& progress, const std::string& step, const std::string& count)
	{
		motion.Follow(progress);
		const Ui::SplashMoment moment = motion.Move(0.01f);
		CHECK_EQ(moment.Step, step);
		CHECK_EQ(moment.Count, count);
	};
	check({.Step = LoadStep::Graphics, .Detail = "Vulkan 1.3"}, "Starting graphics", "Vulkan 1.3");
	check({.Step = LoadStep::Shaders}, "Preparing shaders", "");
	check({.Step = LoadStep::Plugins, .Done = 1, .All = 2}, "Loading plugins", "1 of 2");
	check({.Step = LoadStep::Assets, .Done = 999, .All = 1000}, "Loading assets", "999 of 1,000");
	check({.Step = LoadStep::Assets, .Done = 123456, .All = 1234567}, "Loading assets", "123,456 of 1,234,567");
	check({.Step = LoadStep::Scene, .Detail = "Main"}, "Opening the scene", "Main");
	check({.Step = LoadStep::Ready}, "Ready", "");
}

TEST_CASE("The splash screen moves on smoothly and never back")
{
	Ui::SplashMotion motion;
	float last = 0;
	const auto wait = [&](float seconds)
	{
		for (float passed = 0; passed < seconds; passed += 0.02f)
		{
			const Ui::SplashMoment moment = motion.Move(0.02f);
			CHECK(moment.Share >= last);
			CHECK(moment.Share - last < 0.08f);
			CHECK(moment.Glow == 0);
			last = moment.Share;
		}
	};
	// The graphics card says nothing until it is there.
	motion.Follow({.Step = LoadStep::Graphics});
	wait(0.5f);
	CHECK(last > 0.05f);
	const float early = last;
	wait(0.5f);
	CHECK(last > early);
	wait(30);
	CHECK(last < 0.3f); // Where the next step begins.

	motion.Follow({.Step = LoadStep::Assets, .Done = 0, .All = 200});
	wait(2);
	CHECK(last == doctest::Approx(0.5f).epsilon(0.01));
	motion.Follow({.Step = LoadStep::Assets, .Done = 100, .All = 200});
	wait(2);
	CHECK(last == doctest::Approx(0.71f).epsilon(0.01));
	// More was found meanwhile.
	motion.Follow({.Step = LoadStep::Assets, .Done = 100, .All = 400});
	wait(1);
	CHECK(last == doctest::Approx(0.71f).epsilon(0.01));
	CHECK_FALSE(motion.IsOver());
}

TEST_CASE("Once everything is there the splash screen stays for half a second and falls apart")
{
	Ui::SplashMotion motion;
	motion.Follow({.Step = LoadStep::Graphics});
	motion.Move(0.02f); // However fast the editor was.
	motion.Follow({.Step = LoadStep::Ready});
	float seconds = 0;
	Ui::SplashMoment last;
	while (!motion.IsOver() && seconds < 10)
	{
		const Ui::SplashMoment moment = motion.Move(0.01f);
		seconds += 0.01f;
		CAPTURE(seconds);
		// The eye waits for the last line, and the rest for the eye.
		if (moment.Share < 1)
			CHECK(moment.Glow == 0);
		if (moment.Glow < 1)
			CHECK(moment.Gone == 0);
		CHECK(moment.Glow >= last.Glow);
		CHECK(moment.Gone >= last.Gone);
		CHECK((moment.Gone > 0) == (seconds > 0.504f));
		last = moment;
	}
	CHECK(last.Share == 1);
	CHECK(last.Glow == 1);
	CHECK(last.Gone == 1);
	CHECK(seconds < 1.05f);
	CHECK(motion.Move(5) == last);
}

TEST_CASE("A project that is opened later begins at its own step")
{
	Ui::SplashMotion motion;
	motion.Follow({.Step = LoadStep::Plugins});
	CHECK(motion.Move(0).Share == doctest::Approx(0.45f));
}

TEST_CASE("Without motion the splash screen changes only when something has been done, and nobody waits for it")
{
	Ui::SplashMotion motion(true);
	motion.Follow({.Step = LoadStep::Graphics});
	CHECK(motion.Move(3).Share == 0);
	motion.Follow({.Step = LoadStep::Assets, .Done = 1, .All = 2});
	CHECK(motion.Move(0.01f).Share == doctest::Approx(0.71f));
	CHECK(motion.Move(3).Share == doctest::Approx(0.71f));
	motion.Follow({.Step = LoadStep::Ready});
	CHECK(motion.IsOver());
	const Ui::SplashMoment end = motion.Move(0.01f);
	CHECK(end.Share == 1);
	CHECK(end.Glow == 1);
	CHECK(end.Gone == 0);
}

TEST_CASE("The splash screen's pictures lie beside the program and fit each other")
{
	for (const float scale : {1.0f, 1.75f})
	{
		CAPTURE(scale);
		const Result<Ui::SplashLayers> ground = Ui::LoadSplashGround(Pictures(), scale);
		REQUIRE_MESSAGE(ground.IsOk(), ground.GetError().Describe());
		const Result<Ui::SplashLayers> lights = Ui::LoadSplashLights(Pictures(), scale);
		REQUIRE_MESSAGE(lights.IsOk(), lights.GetError().Describe());
		const uvec2 size = Ui::SplashPixels(scale);
		CHECK_EQ(size.x, uint32_t(960 * scale));
		for (const Image* image : {&ground->Ground, &lights->Wireframe, &lights->WireframeLight})
		{
			CHECK_EQ(image->Width, size.x);
			CHECK_EQ(image->Height, size.y);
		}
		CHECK_EQ(lights->EyeGlow.Width, uint32_t(384 * scale));
	}
	const Result<Ui::SplashLayers> none = Ui::LoadSplashGround(Pictures() / "Nowhere", 1);
	REQUIRE_FALSE(none.IsOk());
	CHECK(none.GetError().Describe().find("Splash.jpg") != std::string::npos);
}

#ifdef _WIN32
TEST_CASE("The splash screen goes by itself when everything is ready")
{
	const std::unique_ptr<Ui::SplashScreen> screen = Ui::SplashScreen::Open(Pictures(), {}, {}, false);
	REQUIRE(screen);
	screen->Follow({.Step = LoadStep::Assets, .Done = 1, .All = 2});
	CHECK_FALSE(GoesWithin(*screen, std::chrono::milliseconds(300)));
	screen->KeepInFront();
	screen->Follow({.Step = LoadStep::Ready});
	CHECK(GoesWithin(*screen, std::chrono::seconds(10)));
	screen->KeepInFront(); // Nothing is there any more, and nobody waits.
}

TEST_CASE("The splash screen goes at once when it has to, and nobody misses it when it cannot be shown")
{
	const auto begin = std::chrono::steady_clock::now();
	for (int i = 0; i < 3; i++)
		Ui::SplashScreen::Open(Pictures(), {}, {}, false).reset();
	CHECK(std::chrono::steady_clock::now() - begin < std::chrono::seconds(10));

	const std::unique_ptr<Ui::SplashScreen> screen = Ui::SplashScreen::Open(Pictures() / "Nowhere", {}, {}, false);
	REQUIRE(screen);
	CHECK(GoesWithin(*screen, std::chrono::seconds(10)));
}
#endif

TEST_CASE_FIXTURE(SessionFixture, "Opening a project says what is being loaded, in this order")
{
	const Tests::TemporaryFolder folder;
	const std::filesystem::path project = folder / "Game";
	Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(project)}, {"Scene", "Flat"}})));
	REQUIRE(SavePng(project / "A.png", Plain({2, 2}, {1, 2, 3, 255})).IsOk());
	REQUIRE(SavePng(project / "B.png", Plain({2, 2}, {1, 2, 3, 255})).IsOk());

	SessionFixture other;
	std::vector<LoadProgress> told;
	other.Editor->FollowLoading([&](const LoadProgress& progress) { told.push_back(progress); });
	const std::string arguments = WriteJson(Json::MakeObject({{"Folder", PathToUtf8(project)}}));
	other.Run("Project.Open", arguments);
	REQUIRE_GE(told.size(), 5);
	CHECK(told.front().Step == LoadStep::Plugins);
	CHECK(std::ranges::is_sorted(told, {}, &LoadProgress::Step));
	CHECK(told.back().Step == LoadStep::Scene);
	CHECK_EQ(told.back().Detail, "Main");
	const LoadProgress& last = told[told.size() - 2];
	CHECK(last.Step == LoadStep::Assets);
	CHECK_GE(last.All, 2);
	CHECK_EQ(last.Done, last.All);

	told.clear();
	other.Editor->FollowLoading({});
	other.Run("Project.Open", arguments);
	CHECK(told.empty());
}

namespace
{

struct MadeUpSplash : Ui::SplashScreen // Counts what becomes of it.
{
	struct Seen
	{
		int Opened = 0, Gone = 0;
		bool IsInFront = false, IsOver = false;
		LoadStep Last = LoadStep::Graphics;
	};
	explicit MadeUpSplash(Seen& seen)
		: Of(seen)
	{
		Of.Opened++;
	}
	~MadeUpSplash() override { Of.Gone++; }
	void Follow(const LoadProgress& progress) override { Of.Last = progress.Step; }
	void KeepInFront() override { Of.IsInFront = true; }
	bool IsOver() const override { return Of.IsOver; }

	Seen& Of;
};

struct LoadingFixture
{
	MadeUpSplash::Seen Seen;
	Ui::LoadingScreen Loading{[this](const LoadProgress& begin)
		{
			Seen.Last = begin.Step;
			return std::make_unique<MadeUpSplash>(Seen);
		}};
};

} // namespace

TEST_CASE_FIXTURE(LoadingFixture, "The splash screen is seen once, and not again for a project that is opened later")
{
	Loading.Follow({.Step = LoadStep::Graphics});
	Loading.Follow({.Step = LoadStep::Shaders});
	SUBCASE("in the projects menu, right away")
	{
		Loading.KeepInFront();
		Loading.Finish();
		CHECK(Seen.IsInFront);
		CHECK(Seen.Last == LoadStep::Ready);
		CHECK_EQ(Seen.Gone, 0); // It is still falling apart when a project is chosen, and goes on with that.
		Loading.Follow({.Step = LoadStep::Assets});
		CHECK(Seen.Last == LoadStep::Ready);
		CHECK_EQ(Seen.Gone, 0);
	}
	SUBCASE("in the projects menu, a while later")
	{
		Loading.Finish();
		Seen.IsOver = true;
		CHECK_FALSE(Loading.WaitForPicture());
		CHECK_EQ(Seen.Gone, 1);
		Loading.Follow({.Step = LoadStep::Assets});
	}
	SUBCASE("after a project that could not be opened")
	{
		Loading.Drop();
		CHECK_EQ(Seen.Gone, 1);
		Loading.Follow({.Step = LoadStep::Assets});
	}
	SUBCASE("in the editor")
	{
		CHECK(Loading.WaitForPicture());
		CHECK_FALSE(Loading.WaitForPicture()); // One was drawn.
		CHECK(Seen.Last == LoadStep::Ready);
		Seen.IsOver = true;
		Loading.WaitForPicture();
		CHECK_EQ(Seen.Gone, 1);
		Loading.Follow({.Step = LoadStep::Assets});
		CHECK_FALSE(Loading.WaitForPicture());
	}
	CHECK_EQ(Seen.Opened, 1);
}

TEST_SUITE_END();
