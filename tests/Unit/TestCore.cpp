#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Result.h"

#include <doctest/doctest.h>

#include <thread>

using namespace Engine;

TEST_SUITE_BEGIN("Core");

TEST_CASE("An error says where it happened as far as that is known")
{
	CHECK_EQ(Error{"it broke"}.Describe(), "it broke");
	CHECK_EQ(Error{"it broke", "A.scene"}.Describe(), "A.scene: it broke");
	CHECK_EQ(Error{"it broke", "A.scene", 12}.Describe(), "A.scene:12: it broke");
	CHECK_EQ(Error{"it broke", "A.scene", 12, 5}.Describe(), "A.scene:12:5: it broke");
}

TEST_CASE("A result holds a value or an error")
{
	Result<int> good = 3;
	REQUIRE(good.IsOk());
	CHECK_EQ(*good, 3);
	const Result<int> bad = Error{"no"};
	REQUIRE_FALSE(bad.IsOk());
	CHECK_EQ(bad.GetError().Message, "no");
	CHECK(Result<void>().IsOk());
	CHECK_FALSE(Result<void>(Error{"no"}).IsOk());
}

TEST_CASE("The log gives back what came after a line")
{
	Log::SetEcho(false);
	const uint64_t before = Log::LastNumber();
	Log::Info("Test", "one {}", 1);
	Log::Warning("Test", "two");
	const uint64_t between = Log::LastNumber();
	Log::Error("Other", "three");

	const auto all = Log::ReadAfter(before);
	REQUIRE_EQ(all.size(), 3);
	CHECK_EQ(all[0].Message, "one 1");
	CHECK_EQ(all[0].Level, LogLevel::Info);
	CHECK_EQ(all[2].Source, "Other");
	CHECK_EQ(all[2].Number, before + 3);
	REQUIRE_EQ(Log::ReadAfter(between).size(), 1);
	CHECK(Log::ReadAfter(Log::LastNumber()).empty());
	CHECK(Log::ReadAfter(Log::LastNumber() + 100).empty());
	Log::SetEcho(true);
}

TEST_CASE("The log keeps the newest lines when there are too many, from several threads")
{
	Log::SetEcho(false);
	{
		std::vector<std::jthread> threads;
		for (int t = 0; t < 4; ++t)
			threads.emplace_back(
				[]
				{
					for (size_t i = 0; i < Log::MostEntries / 2; ++i)
						Log::Debug("Test", "{}", i);
				});
	}
	const auto kept = Log::ReadAfter(0);
	REQUIRE_EQ(kept.size(), Log::MostEntries);
	CHECK_EQ(kept.back().Number, Log::LastNumber());
	for (size_t i = 1; i < kept.size(); ++i)
		REQUIRE_EQ(kept[i].Number, kept[i - 1].Number + 1);
	Log::SetEcho(true);
}

TEST_CASE("Files are written whole, read back, and missing ones named")
{
	const std::filesystem::path folder = std::filesystem::temp_directory_path() / PathFromUtf8("Engine Tests \xC3\xA9");
	std::filesystem::remove_all(folder);
	const std::filesystem::path file = folder / "deep" / "a.txt";
	REQUIRE(WriteTextFile(file, "first\r\nline").IsOk());
	REQUIRE(WriteTextFile(file, "second").IsOk());
	Result<std::string> text = ReadTextFile(file);
	REQUIRE(text.IsOk());
	CHECK_EQ(*text, "second");
	size_t files = 0;
	for (const auto& entry : std::filesystem::directory_iterator(file.parent_path()))
		files += entry.exists() ? 1 : 0;
	CHECK_EQ(files, 1); // Nothing is left beside it.

	const auto missing = ReadTextFile(folder / "none.txt");
	REQUIRE_FALSE(missing.IsOk());
	CHECK(missing.GetError().File.find("none.txt") != std::string::npos);
	CHECK_FALSE(ReadFile(folder).IsOk());
	CHECK_FALSE(WriteTextFile(folder, "a folder is there").IsOk());
	std::filesystem::remove_all(folder);
}

TEST_SUITE_END();
