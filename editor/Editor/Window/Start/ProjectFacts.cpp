#include "Editor/Window/Start/ProjectFacts.h"

#include "Engine/Core/File.h"
#include "Engine/Core/Hash.h"
#include "Engine/Game/Project.h"

#include <array>
#include <chrono>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

ProjectFacts ReadProjectFacts(const std::filesystem::path& folder)
{
	ProjectFacts facts;
	std::error_code code;
	const std::filesystem::path path = folder / s_ProjectFileName;
	facts.IsThere = std::filesystem::is_regular_file(path, code);
	if (!facts.IsThere)
		return facts;
	const Result<ProjectFile> file = ReadProjectFile(path);
	if (!file)
	{
		facts.Problem = file.GetError().Describe();
		return facts;
	}
	facts.EngineVersion = file->EngineVersion;
	facts.StartScene = PathToUtf8(PathFromUtf8(file->Settings.StartScene).stem());
	facts.PluginCount = file->Settings.Plugins.size();
	return facts;
}

std::filesystem::path PictureOfProject(const std::filesystem::path& pictures, std::string_view folder)
{
	return pictures.empty() ? pictures : pictures / std::format("{:016x}.png", HashText(folder));
}

int64_t SecondsNow()
{
	return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
		.count();
}

std::tm LocalTime(int64_t seconds)
{
	const auto time = static_cast<std::time_t>(seconds);
	std::tm local{};
#ifdef _WIN32
	localtime_s(&local, &time);
#else
	localtime_r(&time, &local);
#endif
	return local;
}

std::string DayText(const std::tm& then, const std::tm& now)
{
	const auto dayOf = [](const std::tm& time)
	{
		return std::chrono::sys_days(std::chrono::year(time.tm_year + 1900) /
									 std::chrono::month(static_cast<unsigned>(time.tm_mon + 1)) /
									 std::chrono::day(static_cast<unsigned>(time.tm_mday)));
	};
	const auto ago = (dayOf(now) - dayOf(then)).count();
	if (ago == 0)
		return "Today";
	if (ago == 1)
		return "Yesterday";
	constexpr std::array<const char*, 12> Months = {
		"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
	std::string text = std::format("{} {}", then.tm_mday, Months[static_cast<size_t>(then.tm_mon)]);
	if (then.tm_year != now.tm_year)
		text += std::format(" {}", then.tm_year + 1900);
	return text;
}

std::string MomentText(const std::tm& then, const std::tm& now)
{
	return std::format("{}, {:02}:{:02}", DayText(then, now), then.tm_hour, then.tm_min);
}

std::string SizeText(uint64_t bytes)
{
	if (bytes < 1000)
		return std::format("{} B", bytes);
	constexpr std::array<const char*, 4> Units = {"KB", "MB", "GB", "TB"};
	double size = double(bytes) / 1024;
	size_t unit = 0;
	for (; size >= 999.5 && unit + 1 < Units.size(); unit++)
		size /= 1024;
	return size < 9.95 ? std::format("{:.1f} {}", size, Units[unit]) : std::format("{:.0f} {}", size, Units[unit]);
}

std::optional<uint64_t> FolderSizes::Of(const std::filesystem::path& folder)
{
	const auto [found, isNew] = m_Counts.try_emplace(folder);
	Count& count = found->second;
	if (isNew)
		count.Running = std::async(std::launch::async,
			[this, folder]
			{
				uint64_t sum = 0;
				std::error_code code;
				// Links are not followed, and what may not be read is left out.
				std::filesystem::recursive_directory_iterator file(
					folder, std::filesystem::directory_options::skip_permission_denied, code);
				for (; !code && file != std::filesystem::end(file) && !m_HasToStop; file.increment(code))
				{
					std::error_code gone;
					if (!file->is_regular_file(gone) || gone)
						continue;
					if (const uintmax_t size = file->file_size(gone); !gone)
						sum += size;
				}
				return sum;
			});
	if (count.Running.valid() && count.Running.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
		count.Bytes = count.Running.get();
	return count.Bytes;
}

} // namespace Engine::Editor::Ui
