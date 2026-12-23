#pragma once
// The file that says what a plugin is, Plugin.json in its folder. It is read without running anything of the plugin.
#include "Engine/Reflect/Type.h"

#include <filesystem>
#include <string>
#include <vector>

namespace Engine
{

inline constexpr const char* s_ManifestFileName = "Plugin.json";

struct PluginNeed
{
	std::string Id;
	std::string Version; // At least this one, with the same first number.
};
void Describe(StructBuilder<PluginNeed>& type);

struct PluginManifest
{
	std::string Id;
	std::string Name;
	std::string Note;
	std::string Version = "1.0.0";
	std::string EngineApi; // "1.0": the version of the interface it was written for.
	std::string Runtime;   // The names of its modules, without ending. Either may be empty, not both.
	std::string Editor;
	std::vector<PluginNeed> Requires;
};
void Describe(StructBuilder<PluginManifest>& type);

Result<PluginManifest> LoadPluginManifest(const std::filesystem::path& folder);

// "1.2.3", also with fewer numbers, compared number by number. Text that is no version counts as 0.
int CompareVersions(std::string_view a, std::string_view b);
int MajorVersion(std::string_view version);

struct FoundPlugin
{
	std::filesystem::path Folder;
	PluginManifest Manifest;
};

// The plugins in these folders and, where a folder is itself one, that. When two have the same id the first counts, and
// `problems` says so, as it does of manifests that cannot be read.
std::vector<FoundPlugin> FindPlugins(const std::vector<std::filesystem::path>& folders, std::vector<Error>& problems);

} // namespace Engine
