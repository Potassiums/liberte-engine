#include "Engine/World/Scene.h"

#include "Engine/Core/File.h"

#include <format>
#include <map>
#include <set>

namespace Engine
{

Json SaveScene(const World& world)
{
	std::map<std::string, int> versions;
	Json entities = Json::MakeArray();
	for (const Entity entity : world.InOrder())
	{
		Json components = Json::MakeObject();
		for (const std::string& name : world.ComponentsOf(entity))
		{
			ComponentData data = *world.Read(entity, name);
			// Two versions of one type meet only when a kept component is older or newer than the rest.
			const auto [known, isNew] = versions.try_emplace(name, data.Version);
			if (!isNew && known->second != data.Version)
				components.Set(std::format("{}@{}", name, data.Version), std::move(data.Fields));
			else
				components.Set(name, std::move(data.Fields));
		}
		Json out = Json::MakeObject({{"id", world.IdOf(entity).ToText()}, {"name", world.NameOf(entity)}});
		if (world.ParentOf(entity) != Entity::None)
			out.Set("parent", world.IdOf(world.ParentOf(entity)).ToText());
		out.Set("components", std::move(components));
		entities.Append(std::move(out));
	}
	Json versionList = Json::MakeObject();
	for (const auto& [name, version] : versions)
		versionList.Set(name, version);
	return Json::MakeObject({{"format", s_SceneFormat}, {"kind", "Scene"}, {"versions", std::move(versionList)},
		{"entities", std::move(entities)}});
}

namespace
{

class SceneReader
{
public:
	SceneReader(const ComponentRegistry& registry, const std::string& file)
		: m_File(file)
	{
		m_Scene.Content = std::make_unique<World>(registry);
	}

	Result<LoadedScene> Read(const Json& json)
	{
		if (const Result<void> good = ReadAll(json); !good)
		{
			Error error = good.GetError();
			error.File = m_File;
			return error;
		}
		return std::move(m_Scene);
	}

private:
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
		for (const Json::Member& version : (*versions)->AsObject())
		{
			if (!version.Value.IsInteger() || version.Value.AsInteger() < 1 || version.Value.AsInteger() > 1'000'000)
				return version.Value.ErrorHere(
					std::format("the version of {} has to be a whole number of at least 1", version.Name));
			m_Versions[version.Name] = static_cast<int>(version.Value.AsInteger());
		}

		const Result<const Json*> entities = Member(json, "entities", Json::Kind::Array, "a list");
		if (!entities)
			return entities.GetError();
		// First all entities, then the tree: files that were merged by hand may name a parent that comes later.
		for (const Json& entity : (*entities)->AsArray())
			if (const Result<void> good = ReadEntity(entity); !good)
				return good;
		for (const Json& entity : (*entities)->AsArray())
			if (const Result<void> good = ReadParent(entity); !good)
				return good;
		return {};
	}

	Result<void> ReadEntity(const Json& json)
	{
		if (!json.IsObject())
			return json.ErrorHere(std::format("an entity is an object, not {}", json.DescribeValue()));
		if (const Result<void> good = CheckMembers(json, {"id", "name", "parent", "components"}); !good)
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
		int version = 0;
		if (const size_t at = name.find('@'); at != std::string::npos)
		{
			version = std::atoi(name.c_str() + at + 1);
			name.resize(at);
		}
		else if (const auto known = m_Versions.find(name); known != m_Versions.end())
			version = known->second;
		if (version < 1)
			return component.Value.ErrorHere(
				std::format("\"versions\" does not say which version of {} this is", component.Name));
		if (world.Read(entity, name))
			return component.Value.ErrorHere(std::format("\"{}\" has {} twice", world.NameOf(entity), name));
		if (const Result<void> good = world.Write(entity, name, {version, component.Value}); !good)
		{
			Error problem = good.GetError();
			problem.File = m_File;
			problem.Message = std::format("{}: {}", world.NameOf(entity), problem.Message);
			m_Scene.Problems.push_back(std::move(problem));
		}
		return {};
	}

	Result<void> ReadParent(const Json& json)
	{
		World& world = *m_Scene.Content;
		const Result<const Json*> parentText = Member(json, "parent", Json::Kind::String, "the id of an entity", false);
		if (!parentText)
			return parentText.GetError();
		if (!*parentText)
			return {};
		const Result<EntityId> parentId = ReadId(**parentText);
		if (!parentId)
			return parentId.GetError();
		const Entity entity = world.Find(*EntityId::Parse(json.Find("id")->AsString()));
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
		return {};
	}

	std::string m_File;
	std::map<std::string, int> m_Versions;
	LoadedScene m_Scene;
};

} // namespace

Result<LoadedScene> LoadScene(const ComponentRegistry& registry, const Json& json, const std::string& file)
{
	return SceneReader(registry, file).Read(json);
}

Result<void> SaveSceneFile(const std::filesystem::path& path, const World& world)
{
	return WriteJsonFile(path, SaveScene(world));
}

Result<LoadedScene> LoadSceneFile(const std::filesystem::path& path, const ComponentRegistry& registry)
{
	const Result<Json> json = ReadJsonFile(path);
	if (!json)
		return json.GetError();
	return LoadScene(registry, *json, PathToUtf8(path));
}

} // namespace Engine
