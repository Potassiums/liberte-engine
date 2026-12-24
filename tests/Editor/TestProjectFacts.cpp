// What the projects menu says about projects that are not open.
#include "Editor/Window/Start/ProjectFacts.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Product.h"
#include "Engine/Game/Project.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

#include <chrono>
#include <thread>

using namespace Engine;
using namespace Engine::Editor;

TEST_SUITE_BEGIN("Start");

TEST_CASE("A project is described without opening it")
{
	const Tests::TemporaryFolder folder;
	CHECK_FALSE(Ui::ReadProjectFacts(folder / "Nowhere").IsThere);
	CHECK_FALSE(Ui::ReadProjectFacts(folder.Path()).IsThere); // A folder without a project in it.

	ProjectSettings settings{.Name = "A", .StartScene = "Scenes/Große Halle.scene"};
	settings.Plugins = {{.Id = "a.b"}, {.Id = "c.d"}};
	REQUIRE(SaveProjectFile(folder / s_ProjectFileName, settings).IsOk());
	const Ui::ProjectFacts facts = Ui::ReadProjectFacts(folder.Path());
	CHECK(facts.IsThere);
	CHECK_EQ(facts.EngineVersion, ProductVersion);
	CHECK_EQ(facts.StartScene, "Große Halle");
	CHECK_EQ(facts.PluginCount, 2);
	CHECK_EQ(facts.Problem, "");

	REQUIRE(WriteTextFile(folder / s_ProjectFileName, "{").IsOk());
	const Ui::ProjectFacts broken = Ui::ReadProjectFacts(folder.Path());
	CHECK(broken.IsThere);
	CHECK(broken.Problem.find(s_ProjectFileName) != std::string::npos);
}

TEST_CASE("Days are said as people say them")
{
	const auto at = [](int year, int month, int day, int hour = 12, int minute = 0)
	{
		std::tm time{};
		time.tm_year = year - 1900;
		time.tm_mon = month - 1;
		time.tm_mday = day;
		time.tm_hour = hour;
		time.tm_min = minute;
		return time;
	};
	const std::tm now = at(2027, 1, 1, 0, 5);
	CHECK_EQ(Ui::DayText(at(2027, 1, 1, 0, 1), now), "Today");
	CHECK_EQ(Ui::DayText(at(2026, 12, 31, 23, 59), now), "Yesterday"); // Six minutes ago, and in another year.
	CHECK_EQ(Ui::DayText(at(2026, 12, 30), now), "30 Dec 2026");
	CHECK_EQ(Ui::DayText(at(2026, 5, 2), at(2026, 12, 24)), "2 May");
	CHECK_EQ(Ui::DayText(at(2026, 2, 28), at(2026, 3, 1)), "Yesterday");
	CHECK_EQ(Ui::DayText(at(2028, 2, 28), at(2028, 3, 1)), "28 Feb"); // That year has a 29th.
	CHECK_EQ(Ui::DayText(at(2027, 1, 2), now), "2 Jan");              // The clock was set back.
	CHECK_EQ(Ui::MomentText(at(2027, 1, 1, 0, 1), now), "Today, 00:01");
	CHECK_EQ(Ui::MomentText(at(2026, 5, 2, 14, 8), at(2026, 12, 24)), "2 May, 14:08");

	const int64_t seconds = Ui::SecondsNow();
	CHECK_EQ(Ui::DayText(Ui::LocalTime(seconds), Ui::LocalTime(seconds)), "Today");
	CHECK_GE(Ui::LocalTime(seconds).tm_year, 126);
}

TEST_CASE("Sizes are said in the unit that suits them")
{
	CHECK_EQ(Ui::SizeText(0), "0 B");
	CHECK_EQ(Ui::SizeText(999), "999 B");
	CHECK_EQ(Ui::SizeText(1000), "1.0 KB");
	CHECK_EQ(Ui::SizeText(2202010), "2.1 MB");
	CHECK_EQ(Ui::SizeText(10 * 1024 - 1), "10 KB");
	CHECK_EQ(Ui::SizeText(1023 * 1024), "1.0 MB");
	CHECK_EQ(Ui::SizeText(uint64_t(340) << 20), "340 MB");
	CHECK_EQ(Ui::SizeText(uint64_t(3) << 40), "3.0 TB");
	CHECK_EQ(Ui::SizeText(uint64_t(5000) << 40), "5000 TB");
}

TEST_CASE("The room a folder takes is counted while the editor goes on")
{
	const Tests::TemporaryFolder folder;
	REQUIRE(WriteTextFile(folder / "A.txt", std::string(1000, 'a')).IsOk());
	REQUIRE(WriteTextFile(folder / "Deep/Deeper/B.txt", std::string(234, 'b')).IsOk());
	Ui::FolderSizes sizes;
	const auto wait = [&](const std::filesystem::path& of)
	{
		const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
		while (!sizes.Of(of) && std::chrono::steady_clock::now() < end)
			std::this_thread::sleep_for(std::chrono::milliseconds(2));
		return sizes.Of(of);
	};
	CHECK_EQ(wait(folder.Path()).value_or(0), 1234);
	CHECK_EQ(wait(folder / "Nowhere").value_or(1), 0);
	// Going away while it counts is no harm.
	Ui::FolderSizes other;
	static_cast<void>(other.Of(folder.Path()));
}

TEST_SUITE_END();
