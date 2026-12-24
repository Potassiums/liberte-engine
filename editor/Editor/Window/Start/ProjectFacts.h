#pragma once
// What the projects menu says about a project that is not open, in the words it says it with.
#include <atomic>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <future>
#include <map>
#include <optional>
#include <string>

namespace Engine::Editor::Ui
{

struct ProjectFacts
{
	bool IsThere = false;
	std::string EngineVersion; // Empty: saved before that was kept.
	std::string StartScene;    // Its name without folder and ending. Empty: it has none.
	size_t PluginCount = 0;
	std::string Problem; // Why nothing is known, if its file cannot be read.
};
ProjectFacts ReadProjectFacts(const std::filesystem::path& folder);
// How it looked when it was closed last: a file in the folder that has those of all projects. Empty without one.
std::filesystem::path PictureOfProject(const std::filesystem::path& pictures, std::string_view folder);

int64_t SecondsNow(); // Since 1970, as they are kept in the user's settings.
std::tm LocalTime(int64_t seconds);
std::string DayText(const std::tm& then, const std::tm& now);    // "Today", "Yesterday", "21 Dec", "21 Dec 2025"
std::string MomentText(const std::tm& then, const std::tm& now); // "Today, 14:08"
std::string SizeText(uint64_t bytes);                            // "2.1 MB"

// How much room folders take. A large project has tens of thousands of files, so they are counted on other threads.
class FolderSizes
{
public:
	FolderSizes() = default;
	~FolderSizes() { m_HasToStop = true; } // The futures wait for their threads.
	FolderSizes(const FolderSizes&) = delete;
	FolderSizes& operator=(const FolderSizes&) = delete;

	// Nothing as long as they are being counted, which begins when it is asked for the first time.
	std::optional<uint64_t> Of(const std::filesystem::path& folder);

private:
	struct Count
	{
		std::future<uint64_t> Running;
		std::optional<uint64_t> Bytes;
	};
	std::atomic<bool> m_HasToStop = false;
	std::map<std::filesystem::path, Count> m_Counts; // After the flag: these are gone first.
};

} // namespace Engine::Editor::Ui
