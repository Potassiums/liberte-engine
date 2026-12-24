#include "Engine/Core/Base64.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Result.h"
#include "Engine/Core/Text.h"
#include "Engine/Platform/Folders.h"
#include "TemporaryFolder.h"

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
	const Tests::TemporaryFolder temporary;
	const std::filesystem::path folder = temporary / PathFromUtf8("With a space and \xC3\xA9");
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
}

TEST_CASE("A star in a pattern stands for any text")
{
	CHECK(MatchesPattern("Tree", "Tree"));
	CHECK_FALSE(MatchesPattern("Tree 2", "Tree"));
	CHECK_FALSE(MatchesPattern("tree", "Tree"));
	CHECK(MatchesPattern("Tree 2", "Tree*"));
	CHECK(MatchesPattern("Tree", "Tree*"));
	CHECK(MatchesPattern("Big Tree 2", "*Tree*"));
	CHECK(MatchesPattern("abcabd", "*ab*d"));
	CHECK(MatchesPattern("aaab", "*ab"));
	CHECK_FALSE(MatchesPattern("aaab", "*ac"));
	CHECK(MatchesPattern("", "**"));
	CHECK_FALSE(MatchesPattern("a", ""));
	CHECK_FALSE(MatchesPattern("", "a"));
}

TEST_CASE("Names are the same whatever their case")
{
	CHECK(IsSameName("Speed", "sPEED"));
	CHECK(IsSameName("", ""));
	CHECK_FALSE(IsSameName("Speed", "Speeds"));
	CHECK_FALSE(IsSameName("[", "{"));
}

TEST_CASE("A path that leads out of its folder is refused")
{
	const Tests::TemporaryFolder folder;
	const std::filesystem::path inside = std::filesystem::weakly_canonical(folder / "Project");
	const auto find = [&](std::string_view path)
	{
		const Result<std::filesystem::path> found = FindInside(inside, PathFromUtf8(path));
		return found ? PathToUtf8(found->lexically_relative(inside)) : "refused";
	};
	CHECK_EQ(find("Scenes/Main.scene"), "Scenes/Main.scene");
	CHECK_EQ(find("Scenes/../Main.scene"), "Main.scene");
	CHECK_EQ(find("..Main.scene"), "..Main.scene");
	CHECK_EQ(find(PathToUtf8(inside) + "/Größe.scene"), "Größe.scene");
	for (const char* path : {"", ".", "..", "../Main.scene", "Scenes/../../Main.scene", "../Project 2/A.scene"})
		CHECK_MESSAGE(find(path) == "refused", path);
	CHECK_EQ(find(PathToUtf8(folder / "Main.scene")), "refused");
#ifdef _WIN32
	CHECK_EQ(find("D:/Main.scene"), "refused");
	CHECK_EQ(find("D:Main.scene"), "refused");
	CHECK_EQ(find("//server/share/Main.scene"), "refused");
#endif
	const Result<std::filesystem::path> refused = FindInside(inside, "../A.scene");
	CHECK_EQ(refused.GetError().Describe(), "../A.scene: has to be something inside " + PathToUtf8(inside));
}

TEST_CASE("Bytes survive as base64")
{
	const auto encode = [](std::string_view text) { return EncodeBase64(std::as_bytes(std::span(text))); };
	CHECK_EQ(encode(""), "");
	CHECK_EQ(encode("f"), "Zg==");
	CHECK_EQ(encode("fo"), "Zm8=");
	CHECK_EQ(encode("foo"), "Zm9v");
	CHECK_EQ(encode("foobar"), "Zm9vYmFy");
	std::vector<std::byte> bytes;
	for (int i = 0; i < 300; i++)
	{
		bytes.push_back(std::byte(i * 37));
		CHECK(DecodeBase64(EncodeBase64(bytes)) == bytes);
	}
	CHECK_FALSE(DecodeBase64("Zm9v!").has_value());
}

TEST_CASE("The program knows the folder it lies in")
{
	CHECK(std::filesystem::equivalent(ProgramFolder(), PathFromUtf8(EDITOR_PROGRAM).parent_path()));
}

TEST_SUITE_END();
