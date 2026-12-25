#include "Engine/World/PrefabBook.h"

#include "Engine/World/Scene.h"

#include <algorithm>
#include <format>
#include <unordered_set>

namespace Engine
{

PrefabBook::PrefabBook(const ComponentRegistry& registry, AssetView& assets)
	: m_Registry(registry),
	  m_Assets(assets)
{
}

std::shared_ptr<const PrefabContent> PrefabBook::GetLatest(AssetId prefab)
{
	if (const auto now = Get(prefab))
		return *now;
	const auto last = m_Pages.find(prefab);
	return last == m_Pages.end() ? nullptr : last->second.Content;
}

bool PrefabBook::IsRight(const Page& page)
{
	if (page.SeenRevision == m_Assets.Revision())
		return true;
	const AssetEntry* const entry = m_Assets.Find(page.Content->Id);
	return entry && entry->Version == page.Version && entry->Name == page.Content->Name &&
		   std::ranges::all_of(page.Content->Entities->Links(),
			   [&](const auto& link)
			   {
				   const Result<std::shared_ptr<const PrefabContent>> now = Get(link.second->Prefab);
				   return (now ? *now : nullptr) == link.second->Content;
			   });
}

std::string PrefabBook::NameOf(AssetId prefab) const
{
	const AssetEntry* const entry = m_Assets.Find(prefab);
	return entry ? entry->Name : prefab.ToText();
}

Result<std::shared_ptr<const PrefabContent>> PrefabBook::Get(AssetId id)
{
	if (const auto open = std::ranges::find(m_Open, id); open != m_Open.end())
	{
		std::string way;
		for (auto each = open; each != m_Open.end(); ++each)
			way += NameOf(*each) + " in ";
		return Error{std::format("the prefab {0} contains itself: {1}{0}", NameOf(id), way)};
	}
	m_Open.push_back(id);
	const auto close = [this](auto result)
	{
		m_Open.pop_back();
		return result;
	};
	using Answer = Result<std::shared_ptr<const PrefabContent>>;
	if (const auto found = m_Pages.find(id); found != m_Pages.end() && IsRight(found->second))
	{
		Page& page = m_Pages.at(id); // Others may have come while it was looked through.
		page.SeenRevision = m_Assets.Revision();
		return close(Answer(page.Content));
	}
	const Result<std::shared_ptr<const Prefab>> prefab = m_Assets.Load<Prefab>(id);
	if (!prefab)
		return close(Answer(prefab.GetError()));
	const AssetEntry entry = *m_Assets.Find(id);
	Result<LoadedScene> scene = LoadPrefab(m_Registry, **prefab, entry.Path, this);
	if (!scene)
		return close(Answer(scene.GetError()));
	auto content = std::make_shared<PrefabContent>();
	content->Id = id;
	content->Name = entry.Name;
	content->Root = scene->Content->ChildrenOf(Entity::None).front();
	content->Entities = std::move(scene->Content);
	content->Problems = std::move(scene->Problems);
	m_Pages[id] = {content, entry.Version, m_Assets.Revision()};
	return close(Answer(std::move(content)));
}

std::vector<Error> RefreshCopies(World& world, PrefabBook& prefabs)
{
	std::vector<Error> problems;
	if (world.Links().empty())
		return problems;
	std::unordered_set<const PrefabContent*> told;
	std::vector<Entity> copies; // In the order of the outliner: that of a hash table is another one each time.
	for (const Entity entity : world.InOrder())
		if (world.LinkOf(entity))
			copies.push_back(entity);
	for (const Entity copy : copies)
	{
		const PrefabLink& link = *world.LinkOf(copy);
		const Result<std::shared_ptr<const PrefabContent>> content = prefabs.Get(link.Prefab);
		if (!content || *content == link.Content)
			continue;
		if (told.insert(content->get()).second)
			problems.insert(problems.end(), (*content)->Problems.begin(), (*content)->Problems.end());
		const Result<std::vector<Error>> made = MakeCopy(world, copy, DescribeCopy(world, copy), *content);
		for (Error problem : made ? *made : std::vector{made.GetError()})
		{
			problem.Message = std::format("{}: {}", world.NameOf(copy), problem.Message);
			problems.push_back(std::move(problem));
		}
	}
	return problems;
}

} // namespace Engine
