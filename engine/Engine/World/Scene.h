#pragma once
// Worlds as files. The entities stand in the order of the outliner, each with its parent's id, components sorted by
// name, every field written out: saving what was loaded gives the same file, and a change moves only its own lines.
#include "Engine/World/World.h"

#include <filesystem>

namespace Engine
{

inline constexpr int s_SceneFormat = 1;

Json SaveScene(const World& world);

struct LoadedScene
{
	std::unique_ptr<World> Content;
	// What did not stop it: components that could not be read and were kept as they were.
	std::vector<Error> Problems;
};

// `file` is only for messages.
Result<LoadedScene> LoadScene(const ComponentRegistry& registry, const Json& json, const std::string& file = {});

Result<void> SaveSceneFile(const std::filesystem::path& path, const World& world);
Result<LoadedScene> LoadSceneFile(const std::filesystem::path& path, const ComponentRegistry& registry);

} // namespace Engine
