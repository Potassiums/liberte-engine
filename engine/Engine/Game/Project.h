#pragma once
// A project: a folder with a file of settings in it. Everything the project consists of lies in that folder, and is
// named by its path from there, with forward slashes.
#include "Engine/Audio/AudioComponents.h"
#include "Engine/Input/InputMap.h"
#include "Engine/Physics/PhysicsComponents.h"

#include <filesystem>
#include <string>

namespace Engine
{

inline constexpr const char* s_ProjectFileName = "Project.json";
inline constexpr int s_ProjectFormat = 1;

// A plugin that the project needs.
struct PluginUse
{
	std::string Id;
	std::string Version; // The one it was last used with. An older one is not loaded, because it may not know the data.
	int SettingsVersion = 1;
	Json Settings; // What the plugin has set for this project; it alone knows what they are. Null: nothing.

	bool operator==(const PluginUse&) const = default;
};
void Describe(StructBuilder<PluginUse>& type);

struct ProjectSettings
{
	std::string Name;
	std::string StartScene;
	int StepsPerSecond = 60;
	InputMap Input;
	std::vector<CollisionLayer> CollisionLayers;
	AudioSettings Audio;
	std::vector<PluginUse> Plugins;
};
void Describe(StructBuilder<ProjectSettings>& type);

struct ProjectFile
{
	ProjectSettings Settings;
	std::string EngineVersion; // Of the engine that wrote it. Empty: one that did not say so yet.
};

Result<ProjectFile> ReadProjectFile(const std::filesystem::path& path);
Result<ProjectSettings> LoadProjectFile(const std::filesystem::path& path); // Without the rest.
Result<void> SaveProjectFile(const std::filesystem::path& path, const ProjectSettings& settings);

} // namespace Engine
