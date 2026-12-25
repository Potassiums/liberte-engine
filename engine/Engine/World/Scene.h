#pragma once
// Worlds as files. The entities stand in the order of the outliner, each with its parent's id, components sorted by
// name, every field written out: saving what was loaded gives the same file, and a change moves only its own lines.
//
// Of a copy of a prefab there is only its root, with what is different about it. Entities that lie below one of its
// parts name the root as their "parent" and the part, by its id in the prefab, with "below".
#include "Engine/World/PrefabBook.h"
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

// `file` is only for messages. Without `prefabs` copies have only their root, and are saved again as they were.
Result<LoadedScene> LoadScene(
	const ComponentRegistry& registry, const Json& json, const std::string& file = {}, PrefabBook* prefabs = nullptr);

Result<void> SaveSceneFile(const std::filesystem::path& path, const World& world);
Result<LoadedScene> LoadSceneFile(
	const std::filesystem::path& path, const ComponentRegistry& registry, PrefabBook* prefabs = nullptr);

// The same for a world with one entity above all others.
Prefab SavePrefab(const World& world);
Result<LoadedScene> LoadPrefab(const ComponentRegistry& registry, const Prefab& prefab, const std::string& file = {},
	PrefabBook* prefabs = nullptr);

} // namespace Engine
