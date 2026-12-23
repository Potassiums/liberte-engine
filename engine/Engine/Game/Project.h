#pragma once
// A project: a folder with a file of settings in it. Everything the project consists of lies in that folder, and is
// named by its path from there, with forward slashes.
#include "Engine/Input/InputMap.h"

#include <filesystem>
#include <string>

namespace Engine
{

inline constexpr const char* s_ProjectFileName = "Project.json";
inline constexpr int s_ProjectFormat = 1;

struct ProjectSettings
{
	std::string Name;
	std::string StartScene;
	int StepsPerSecond = 60;
	InputMap Input;
};
void Describe(StructBuilder<ProjectSettings>& type);

Result<ProjectSettings> LoadProjectFile(const std::filesystem::path& path);
Result<void> SaveProjectFile(const std::filesystem::path& path, const ProjectSettings& settings);

} // namespace Engine
