#pragma once
// Prefabs as they are read, each once for all its copies.
#include "Engine/World/Prefab.h"

namespace Engine
{

class PrefabBook
{
public:
	// Both have to be there for as long as this is.
	PrefabBook(const ComponentRegistry& registry, AssetView& assets);

	// The same for as long as neither its file nor one of the prefabs in it changes.
	Result<std::shared_ptr<const PrefabContent>> Get(AssetId prefab);
	// The same, or if it cannot be read any more, as it was the last time. Null: that is not known.
	std::shared_ptr<const PrefabContent> GetLatest(AssetId prefab);
	// Lets go of all, because there are other components now.
	void Forget() { m_Pages.clear(); }

private:
	struct Page
	{
		std::shared_ptr<const PrefabContent> Content;
		uint32_t Version = 0;      // Of its file.
		uint64_t SeenRevision = 0; // Of the assets, when it was last known to be right.
	};
	bool IsRight(const Page& page);
	std::string NameOf(AssetId prefab) const;

	const ComponentRegistry& m_Registry;
	AssetView& m_Assets;
	std::unordered_map<AssetId, Page> m_Pages;
	std::vector<AssetId> m_Open; // Those that are being read or looked through, each inside the one before.
};

// Makes those copies anew whose prefab is another one than they were made from. They keep what is different about them.
// One whose prefab cannot be read stays as it is. Returns what went wrong.
std::vector<Error> RefreshCopies(World& world, PrefabBook& prefabs);

} // namespace Engine
