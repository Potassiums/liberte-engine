#include "Engine/World/Scene.h"

#include "Engine/Core/File.h"

#include <array>
#include <format>
#include <map>
#include <set>

namespace Engine
{

namespace
{

// Puts entities into JSON, and notes which versions of the components are in it.
class SceneWriter
{
public:
	explicit SceneWriter(const World& world)
		: m_World(world)
	{
	}

	Json Entities()
	{
		Json entities = Json::MakeArray();
		std::unordered_map<EntityId, EntityId> below; // The parts of copies that entities of the scene are below.
		for (const Entity entity : m_World.InOrder())
		{
			const Entity copy = FindCopy(m_World, entity);
			if (copy != Entity::None && copy != entity)
				continue; // It comes with the prefab.
			const EntityId id = m_World.IdOf(entity);
			Json out = Json::MakeObject({{"id", id.ToText()}, {"name", m_World.NameOf(entity)}});
			if (const auto part = below.find(id); part != below.end())
			{
				out.Set("parent", m_World.IdOf(CopyAbove(entity)).ToText());
				out.Set("below", part->second.ToText());
			}
			else if (m_World.ParentOf(entity) != Entity::None)
				out.Set("parent", m_World.IdOf(m_World.ParentOf(entity)).ToText());
			if (const PrefabLink* link = m_World.LinkOf(entity))
			{
				const CopyChanges changes = ReadChanges(m_World, entity, *link);
				below.insert(changes.Attached.begin(), changes.Attached.end());
				AddCopy(*link, id, changes, out);
			}
			else
			{
				Json components = Json::MakeObject();
				for (const std::string& name : m_World.ComponentsOf(entity))
					AddComponent(components, name, *m_World.Read(entity, name));
				out.Set("components", std::move(components));
			}
			entities.Append(std::move(out));
		}
		return entities;
	}

	Json Versions() const
	{
		Json versions = Json::MakeObject();
		for (const auto& [name, version] : m_Versions)
			versions.Set(name, version);
		return versions;
	}

private:
	Entity CopyAbove(Entity entity) const
	{
		do
			entity = m_World.ParentOf(entity);
		while (!m_World.LinkOf(entity));
		return entity;
	}

	void AddComponent(Json& components, const std::string& name, ComponentData data)
	{
		// Two versions of one type meet only when a kept component is older or newer than the rest.
		const auto [known, isNew] = m_Versions.try_emplace(name, data.Version);
		if (!isNew && known->second != data.Version)
			components.Set(std::format("{}@{}", name, data.Version), std::move(data.Fields));
		else
			components.Set(name, std::move(data.Fields));
	}

	void AddChanges(const EntityChanges& changes, Json& out)
	{
		if (!changes.Name.empty())
			out.Set("name", changes.Name);
		for (const auto& [name, components] :
			std::array{std::pair("changed", &changes.Changed), std::pair("added", &changes.Added)})
		{
			if (components->empty())
				continue;
			Json all = Json::MakeObject();
			for (const auto& [component, data] : *components)
				AddComponent(all, component, data);
			out.Set(name, std::move(all));
		}
		if (changes.Removed.empty())
			return;
		Json removed = Json::MakeArray();
		for (const std::string& name : changes.Removed)
			removed.Append(name);
		out.Set("removed", std::move(removed));
	}

	void AddCopy(const PrefabLink& link, EntityId root, const CopyChanges& changes, Json& out)
	{
		out.Set("prefab", link.Prefab.ToText());
		if (link.Key != root)
			out.Set("key", link.Key.ToText());
		if (!changes.Place.IsNull())
			out.Set("place", changes.Place);
		AddChanges(changes.Root, out);
		if (!changes.Parts.empty())
		{
			Json parts = Json::MakeObject();
			for (const auto& [id, part] : changes.Parts)
			{
				Json one = Json::MakeObject();
				AddChanges(part, one);
				parts.Set(id.ToText(), std::move(one));
			}
			out.Set("parts", std::move(parts));
		}
		if (changes.Without.empty())
			return;
		Json without = Json::MakeArray();
		for (const EntityId id : changes.Without)
			without.Append(id.ToText());
		out.Set("without", std::move(without));
	}

	const World& m_World;
	std::map<std::string, int> m_Versions;
};

} // namespace

Json SaveScene(const World& world)
{
	SceneWriter writer(world);
	Json entities = writer.Entities();
	return Json::MakeObject({{"format", s_SceneFormat}, {"kind", "Scene"}, {"versions", writer.Versions()},
		{"entities", std::move(entities)}});
}

Prefab SavePrefab(const World& world)
{
	assert(world.ChildrenOf(Entity::None).size() == 1);
	SceneWriter writer(world);
	Json entities = writer.Entities();
	return {writer.Versions(), std::move(entities)};
}

namespace
{

class SceneReader
{
public:
	SceneReader(const ComponentRegistry& registry, const std::string& file, PrefabBook* prefabs)
		: m_File(file),
		  m_Prefabs(prefabs)
	{
		m_Scene.Content = std::make_unique<World>(registry);
	}

	Result<LoadedScene> ReadScene(const Json& json) { return Finish(ReadAll(json)); }

	Result<LoadedScene> ReadPrefab(const Prefab& prefab)
	{
		Result<void> good = ReadEntities(prefab.Versions, prefab.Entities);
		if (const size_t count = m_Scene.Content->ChildrenOf(Entity::None).size(); good && count != 1)
			good = Error{std::format(
				"a prefab has one entity above all others, and here {}", count == 0 ? "is none" : "are several")};
		return Finish(good);
	}

private:
	Result<LoadedScene> Finish(const Result<void>& good)
	{
		if (good)
			return std::move(m_Scene);
		Error error = good.GetError();
		if (error.File.empty())
			error.File = m_File;
		return error;
	}

	// A member that has to be there. `kind` is also what the message calls it.
	static Result<const Json*> Member(
		const Json& object, const char* name, Json::Kind kind, const char* description, bool isRequired = true)
	{
		const Json* member = object.Find(name);
		if (!member && !isRequired)
			return nullptr;
		if (!member)
			return object.ErrorHere(std::format("\"{}\" is missing. It has to be {}", name, description));
		if (member->GetKind() != kind)
			return member->ErrorHere(
				std::format("\"{}\" has to be {}, not {}", name, description, member->DescribeValue()));
		return member;
	}

	static Result<EntityId> ReadId(const Json& json)
	{
		const std::optional<EntityId> id = json.IsString() ? EntityId::Parse(json.AsString()) : std::nullopt;
		if (!id || !*id)
			return json.ErrorHere(std::format("an entity's id is 16 hexadecimal digits, not {}", json.DescribeValue()));
		return *id;
	}

	static Result<void> CheckMembers(const Json& object, const std::set<std::string_view>& known)
	{
		for (const Json::Member& member : object.AsObject())
			if (!known.contains(member.Name))
				return member.Value.ErrorHere(std::format("\"{}\" does not belong here", member.Name));
		return {};
	}

	Result<void> ReadAll(const Json& json)
	{
		if (!json.IsObject())
			return json.ErrorHere(std::format("a scene is an object, not {}", json.DescribeValue()));
		const Result<const Json*> kind = Member(json, "kind", Json::Kind::String, "\"Scene\"");
		if (!kind)
			return kind.GetError();
		if ((*kind)->AsString() != "Scene")
			return (*kind)->ErrorHere(
				std::format("this is a file of the kind {}, not a scene", (*kind)->DescribeValue()));
		const Result<const Json*> format = Member(json, "format", Json::Kind::Integer, "a whole number");
		if (!format)
			return format.GetError();
		if ((*format)->AsInteger() < 1 || (*format)->AsInteger() > s_SceneFormat)
			return (*format)->ErrorHere(std::format(
				"the scene has format {}; this program reads up to {}", (*format)->AsInteger(), s_SceneFormat));
		if (const Result<void> good = CheckMembers(json, {"format", "kind", "versions", "entities"}); !good)
			return good;

		const Result<const Json*> versions =
			Member(json, "versions", Json::Kind::Object, "an object with the version of each component");
		if (!versions)
			return versions.GetError();
		const Result<const Json*> entities = Member(json, "entities", Json::Kind::Array, "a list");
		if (!entities)
			return entities.GetError();
		return ReadEntities(**versions, **entities);
	}

	Result<void> ReadEntities(const Json& versions, const Json& entities)
	{
		for (const Json::Member& version : versions.AsObject())
		{
			if (!version.Value.IsInteger() || version.Value.AsInteger() < 1 || version.Value.AsInteger() > 1'000'000)
				return version.Value.ErrorHere(
					std::format("the version of {} has to be a whole number of at least 1", version.Name));
			m_Versions[version.Name] = static_cast<int>(version.Value.AsInteger());
		}

		// First all entities, then the tree: files that were merged by hand may name a parent that comes later. What is
		// below a part of a copy goes to its root at first, and to its place when that is made.
		for (const Json& entity : entities.AsArray())
			if (const Result<void> good = ReadEntity(entity); !good)
				return good;
		for (const Json& entity : entities.AsArray())
			if (entity.Find("below"))
				if (const Result<void> good = ReadParent(entity); !good)
					return good;
		for (const Json& entity : entities.AsArray())
			if (entity.Find("prefab"))
				if (const Result<void> good = ReadCopy(entity); !good)
					return good;
		World& world = *m_Scene.Content;
		for (const Json& entity : entities.AsArray())
			if (!entity.Find("below"))
			{
				if (const Result<void> good = ReadParent(entity); !good)
					return good;
			}
			else if (const Entity at = world.Find(*EntityId::Parse(entity.Find("id")->AsString()));
				world.LinkOf(world.ParentOf(at)))
				world.SetParent(
					at, world.ParentOf(at)); // Its part is not there. So its place is among the others here.
		return {};
	}

	Result<void> ReadEntity(const Json& json)
	{
		if (!json.IsObject())
			return json.ErrorHere(std::format("an entity is an object, not {}", json.DescribeValue()));
		const bool isCopy = json.Find("prefab");
		if (const Result<void> good =
				CheckMembers(json, isCopy ? std::set<std::string_view>{"id", "name", "parent", "below", "prefab", "key",
												"place", "changed", "added", "removed", "parts", "without"}
										  : std::set<std::string_view>{"id", "name", "parent", "below", "components"});
			!good)
			return good;
		const Result<const Json*> idText = Member(json, "id", Json::Kind::String, "16 hexadecimal digits");
		if (!idText)
			return idText.GetError();
		const Result<EntityId> id = ReadId(**idText);
		if (!id)
			return id.GetError();
		World& world = *m_Scene.Content;
		if (const Entity other = world.Find(*id); other != Entity::None)
			return (*idText)->ErrorHere(
				std::format("the id {} is used twice, first by \"{}\"", id->ToText(), world.NameOf(other)));
		const Result<const Json*> name = Member(json, "name", Json::Kind::String, "a text");
		if (!name)
			return name.GetError();
		const Entity entity = world.Create((*name)->AsString(), Entity::None, World::AtEnd, *id);
		if (isCopy)
		{
			m_Copies.insert(*id);
			return {};
		}

		const Result<const Json*> components = Member(json, "components", Json::Kind::Object, "an object");
		if (!components)
			return components.GetError();
		for (const Json::Member& component : (*components)->AsObject())
			if (const Result<void> good = ReadComponent(entity, component); !good)
				return good;
		return {};
	}

	Result<void> ReadComponent(Entity entity, const Json::Member& component)
	{
		World& world = *m_Scene.Content;
		std::string name = component.Name;
		const Result<int> version = ReadVersion(name, component.Value);
		if (!version)
			return version.GetError();
		if (world.Read(entity, name))
			return component.Value.ErrorHere(std::format("\"{}\" has {} twice", world.NameOf(entity), name));
		if (const Result<void> good = world.Write(entity, name, {*version, component.Value}); !good)
			AddProblem(world.NameOf(entity), good.GetError());
		return {};
	}

	// Of a component with this name, "Light" or "Light@2", from which it takes the number. The name is then the one it
	// has now.
	Result<int> ReadVersion(std::string& name, const Json& place) const
	{
		int version = 0;
		if (const size_t at = name.find('@'); at != std::string::npos)
		{
			version = std::atoi(name.c_str() + at + 1);
			name.resize(at);
		}
		else if (const auto known = m_Versions.find(name); known != m_Versions.end())
			version = known->second;
		if (version < 1)
			return place.ErrorHere(std::format("\"versions\" does not say which version of {} this is", name));
		name = m_Scene.Content->Registry().NameNow(name);
		return version;
	}

	void AddProblem(const std::string& entity, Error problem)
	{
		if (problem.File.empty())
			problem.File = m_File;
		problem.Message = std::format("{}: {}", entity, problem.Message);
		m_Scene.Problems.push_back(std::move(problem));
	}

	Result<void> ReadChangesOf(const Json& json, EntityChanges& changes) const
	{
		for (const auto& [name, to] :
			std::array{std::pair("changed", &changes.Changed), std::pair("added", &changes.Added)})
		{
			const Result<const Json*> components = Member(json, name, Json::Kind::Object, "an object", false);
			if (!components)
				return components.GetError();
			if (!*components)
				continue;
			for (const Json::Member& component : (*components)->AsObject())
			{
				std::string known = component.Name;
				const Result<int> version = ReadVersion(known, component.Value);
				if (!version)
					return version.GetError();
				if (!component.Value.IsObject())
					return component.Value.ErrorHere(
						std::format("{} has to be an object, not {}", known, component.Value.DescribeValue()));
				if (!to->insert({known, {*version, component.Value}}).second)
					return component.Value.ErrorHere(std::format("{} is there twice", known));
			}
		}
		const Result<const Json*> removed = Member(json, "removed", Json::Kind::Array, "a list of names", false);
		if (!removed)
			return removed.GetError();
		if (*removed)
			for (const Json& name : (*removed)->AsArray())
			{
				if (!name.IsString())
					return name.ErrorHere(std::format("a component's name is needed, not {}", name.DescribeValue()));
				changes.Removed.insert(m_Scene.Content->Registry().NameNow(name.AsString()));
			}
		return {};
	}

	Result<void> ReadCopy(const Json& json)
	{
		World& world = *m_Scene.Content;
		const Entity root = world.Find(*EntityId::Parse(json.Find("id")->AsString()));
		PrefabLink link;
		const std::optional<AssetId> prefab =
			json.Find("prefab")->IsString() ? AssetId::Parse(json.Find("prefab")->AsString()) : std::nullopt;
		if (!prefab || !*prefab)
			return json.Find("prefab")->ErrorHere(
				std::format("\"prefab\" is the id of an asset, 16 hexadecimal digits, "
							"not {}",
					json.Find("prefab")->DescribeValue()));
		link.Prefab = *prefab;
		link.Key = world.IdOf(root);
		if (const Json* key = json.Find("key"))
		{
			const std::optional<EntityId> read = key->IsString() ? EntityId::Parse(key->AsString()) : std::nullopt;
			if (!read)
				return key->ErrorHere(
					std::format("\"key\" has to be 16 hexadecimal digits, not {}", key->DescribeValue()));
			link.Key = *read;
		}
		CopyChanges& changes = link.Kept;
		const Result<const Json*> place = Member(json, "place", Json::Kind::Object, "an object", false);
		if (!place)
			return place.GetError();
		if (*place)
			changes.Place = **place;
		if (const Result<void> good = ReadChangesOf(json, changes.Root); !good)
			return good;
		const Result<const Json*> parts = Member(json, "parts", Json::Kind::Object, "an object", false);
		if (!parts)
			return parts.GetError();
		if (*parts)
			for (const Json::Member& part : (*parts)->AsObject())
			{
				const std::optional<EntityId> id = EntityId::Parse(part.Name);
				if (!id || !*id)
					return part.Value.ErrorHere(
						std::format("'{}' is no id of an entity: that has 16 hexadecimal digits", part.Name));
				if (!part.Value.IsObject())
					return part.Value.ErrorHere(
						std::format("what is different is an object, not {}", part.Value.DescribeValue()));
				if (const Result<void> good = CheckMembers(part.Value, {"name", "changed", "added", "removed"}); !good)
					return good;
				const Result<const Json*> name = Member(part.Value, "name", Json::Kind::String, "a text", false);
				if (!name)
					return name.GetError();
				EntityChanges& one = changes.Parts[*id];
				if (*name)
					one.Name = (*name)->AsString();
				if (const Result<void> good = ReadChangesOf(part.Value, one); !good)
					return good;
			}
		const Result<const Json*> without = Member(json, "without", Json::Kind::Array, "a list of ids", false);
		if (!without)
			return without.GetError();
		if (*without)
			for (const Json& part : (*without)->AsArray())
			{
				const Result<EntityId> id = ReadId(part);
				if (!id)
					return id.GetError();
				changes.Without.insert(*id);
			}
		if (const auto below = m_Below.find(world.IdOf(root)); below != m_Below.end())
			changes.Attached = std::move(below->second);
		return PutCopy(root, std::move(link));
	}

	Result<void> PutCopy(Entity root, PrefabLink link)
	{
		World& world = *m_Scene.Content;
		const Result<std::shared_ptr<const PrefabContent>> content =
			m_Prefabs ? m_Prefabs->Get(link.Prefab)
					  : Result<std::shared_ptr<const PrefabContent>>(Error{"prefabs are not read here"});
		if (!content)
			AddProblem(world.NameOf(root), content.GetError());
		else if (m_Told.insert(link.Prefab).second)
			for (const Error& problem : (*content)->Problems)
				m_Scene.Problems.push_back(problem);
		const Result<std::vector<Error>> made = MakeCopy(world, root, std::move(link), content ? *content : nullptr);
		if (!made)
			return made.GetError();
		for (const Error& problem : *made)
			AddProblem(world.NameOf(root), problem);
		return {};
	}

	Result<void> ReadParent(const Json& json)
	{
		World& world = *m_Scene.Content;
		const Result<const Json*> parentText = Member(json, "parent", Json::Kind::String, "the id of an entity", false);
		if (!parentText)
			return parentText.GetError();
		const Json* const below = json.Find("below");
		if (!*parentText && below)
			return below->ErrorHere("\"below\" needs a \"parent\", the copy of a prefab to which the part belongs");
		if (!*parentText)
			return {};
		const Result<EntityId> parentId = ReadId(**parentText);
		if (!parentId)
			return parentId.GetError();
		if (below && !m_Copies.contains(*parentId))
			return below->ErrorHere(std::format(
				"\"below\" names a part of a copy of a prefab, and {} is no such copy", parentId->ToText()));
		const EntityId id = *EntityId::Parse(json.Find("id")->AsString());
		const Entity entity = world.Find(id);
		const Entity parent = world.Find(*parentId);
		if (parent == Entity::None)
			return (*parentText)
				->ErrorHere(std::format(
					"the parent of \"{}\", {}, is not in this scene", world.NameOf(entity), parentId->ToText()));
		if (world.IsInside(parent, entity))
			return (*parentText)
				->ErrorHere(std::format(
					"\"{}\" is its own parent, through \"{}\"", world.NameOf(entity), world.NameOf(parent)));
		world.SetParent(entity, parent);
		if (below)
		{
			const Result<EntityId> part = ReadId(*below);
			if (!part)
				return part.GetError();
			m_Below[*parentId][id] = *part;
		}
		return {};
	}

	std::string m_File;
	PrefabBook* m_Prefabs;
	std::map<std::string, int> m_Versions;
	std::set<EntityId> m_Copies;                              // Their roots.
	std::map<EntityId, std::map<EntityId, EntityId>> m_Below; // What is below which part, by the root of the copy.
	std::set<AssetId> m_Told;                                 // The prefabs whose own problems are among those below.
	LoadedScene m_Scene;
};

} // namespace

Result<LoadedScene> LoadScene(
	const ComponentRegistry& registry, const Json& json, const std::string& file, PrefabBook* prefabs)
{
	return SceneReader(registry, file, prefabs).ReadScene(json);
}

Result<LoadedScene> LoadPrefab(
	const ComponentRegistry& registry, const Prefab& prefab, const std::string& file, PrefabBook* prefabs)
{
	return SceneReader(registry, file, prefabs).ReadPrefab(prefab);
}

Result<void> SaveSceneFile(const std::filesystem::path& path, const World& world)
{
	return WriteJsonFile(path, SaveScene(world));
}

Result<LoadedScene> LoadSceneFile(
	const std::filesystem::path& path, const ComponentRegistry& registry, PrefabBook* prefabs)
{
	const Result<Json> json = ReadJsonFile(path);
	if (!json)
		return json.GetError();
	return LoadScene(registry, *json, PathToUtf8(path), prefabs);
}

} // namespace Engine
