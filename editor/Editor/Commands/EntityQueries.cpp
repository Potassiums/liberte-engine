#include "Editor/Commands/EntityQueries.h"

#include "Editor/Session.h"
#include "Engine/Animation/AnimationPlayer.h"
#include "Engine/Core/Text.h"
#include "Engine/Reflect/Schema.h"
#include "Engine/World/Prefab.h"
#include "Engine/World/Transform.h"
#include "Engine/World/World.h"

#include <algorithm>
#include <format>

namespace Engine::Editor
{

namespace
{

struct FindArguments
{
	std::string Name = "*";
	std::vector<std::string> Components;
	EntityId Below;
	int Most = 500;
};
void Describe(StructBuilder<FindArguments>& type)
{
	type.Name("FindArguments");
	type.Field("Name", &FindArguments::Name, {.Note = "* stands for any text: Tree*"});
	type.Field("Components", &FindArguments::Components, {.Note = "Only entities that have all of these"});
	type.Field("Below", &FindArguments::Below, {.Note = "Only what is inside this one, however deep. Null: all"});
	type.Field("Most", &FindArguments::Most, {.Note = "At most so many are returned", .Min = 1});
}

struct ReadArguments
{
	std::vector<EntityId> Entities;
	std::vector<std::string> Components;
};
void Describe(StructBuilder<ReadArguments>& type)
{
	type.Name("ReadArguments");
	type.Field("Entities", &ReadArguments::Entities, {.IsRequired = true});
	type.Field("Components", &ReadArguments::Components, {.Note = "Only these. Empty: all it has"});
}

struct TypesArguments
{
	std::vector<std::string> Names;
	bool Schemas = true;
};
void Describe(StructBuilder<TypesArguments>& type)
{
	type.Name("TypesArguments");
	type.Field("Names", &TypesArguments::Names, {.Note = "Only these. Empty: all there are"});
	type.Field("Schemas", &TypesArguments::Schemas, {.Note = "False: only names and notes, which is shorter"});
}

bool Contains(const std::vector<std::string>& texts, const std::string& text)
{
	return std::ranges::find(texts, text) != texts.end();
}

Json IdOrNull(const World& world, Entity entity)
{
	return entity == Entity::None ? Json() : Json(world.IdOf(entity).ToText());
}

Json ToList(const std::vector<std::string>& texts)
{
	Json out = Json::MakeArray();
	for (const std::string& text : texts)
		out.Append(text);
	return out;
}

Result<Entity> FindEntity(const World& world, EntityId id)
{
	const Entity entity = world.Find(id);
	if (entity == Entity::None)
		return Error{std::format("there is no entity with the id {}", id.ToText())};
	return entity;
}

// A component is known if it is registered, or if some entity keeps one whose plugin is missing.
Result<void> CheckComponents(const World& world, const std::vector<std::string>& names)
{
	for (const std::string& name : names)
	{
		const auto hasKept = [&](Entity entity) { return Contains(world.ComponentsOf(entity), name); };
		if (!world.Registry().Find(name) && std::ranges::none_of(world.InOrder(), hasKept))
			return Error{world.Registry().DescribeUnknown(name)};
	}
	return {};
}

Result<Json> FindEntities(const World& world, const FindArguments& arguments)
{
	Entity below = Entity::None;
	if (arguments.Below)
	{
		const Result<Entity> found = FindEntity(world, arguments.Below);
		if (!found)
			return found.GetError();
		below = *found;
	}
	if (const Result<void> good = CheckComponents(world, arguments.Components); !good)
		return good.GetError();
	Json entities = Json::MakeArray();
	int count = 0;
	for (const Entity entity : world.InOrder(below))
	{
		if ((below != Entity::None && entity == below) || !MatchesPattern(world.NameOf(entity), arguments.Name))
			continue;
		const std::vector<std::string> components = world.ComponentsOf(entity);
		if (!std::ranges::all_of(
				arguments.Components, [&](const std::string& name) { return Contains(components, name); }))
			continue;
		if (++count > arguments.Most)
			continue;
		Json out = Json::MakeObject({{"Entity", world.IdOf(entity).ToText()}, {"Name", world.NameOf(entity)},
			{"Parent", IdOrNull(world, world.ParentOf(entity))}, {"Components", ToList(components)}});
		if (const PrefabLink* link = world.LinkOf(entity))
			out.Set("Prefab", link->Prefab.ToText());
		entities.Append(std::move(out));
	}
	return Json::MakeObject({{"Entities", std::move(entities)}, {"Count", count}});
}

Json ReadPlace(const World& world, Entity entity, AnimationPlayer& player)
{
	const Placement place = FromMatrix(WorldMatrix(world, entity, player));
	return Json::MakeObject({{"Position", ToJson(place.Position)}, {"Rotation", ToJson(place.Rotation)},
		{"Degrees", ToJson(ToEulerDegrees(place.Rotation))}, {"Scale", ToJson(place.Scale)}});
}

Result<Json> ReadEntities(const World& world, AssetDatabase& assets, const ReadArguments& arguments)
{
	AnimationPlayer player(assets);
	if (const Result<void> good = CheckComponents(world, arguments.Components); !good)
		return good.GetError();
	Json entities = Json::MakeArray();
	for (const EntityId id : arguments.Entities)
	{
		const Result<Entity> entity = FindEntity(world, id);
		if (!entity)
			return entity.GetError();
		Json children = Json::MakeArray(), components = Json::MakeObject(), unreadable = Json::MakeObject();
		for (const Entity child : world.ChildrenOf(*entity))
			children.Append(world.IdOf(child).ToText());
		for (const std::string& name : world.ComponentsOf(*entity))
			if (arguments.Components.empty() || Contains(arguments.Components, name))
				components.Set(name, world.Read(*entity, name)->Fields);
		for (const KeptComponent& kept : world.KeptOf(*entity))
			unreadable.Set(kept.Name, kept.Reason);
		Json out = Json::MakeObject({{"Entity", id.ToText()}, {"Name", world.NameOf(*entity)},
			{"Parent", IdOrNull(world, world.ParentOf(*entity))}, {"Children", std::move(children)},
			{"Components", std::move(components)}, {"InWorld", ReadPlace(world, *entity, player)}});
		if (!unreadable.AsObject().empty())
			out.Set("Unreadable", std::move(unreadable));
		if (const Entity copy = FindCopy(world, *entity); copy != Entity::None)
			out.Set("Copy", Json::MakeObject({{"Entity", world.IdOf(copy).ToText()},
								{"Prefab", world.LinkOf(copy)->Prefab.ToText()}}));
		entities.Append(std::move(out));
	}
	assets.CloseFiles();
	return Json::MakeObject({{"Entities", std::move(entities)}});
}

Result<Json> ListTypes(const ComponentRegistry& registry, const TypesArguments& arguments)
{
	for (const std::string& name : arguments.Names)
		if (!registry.Find(name))
			return Error{registry.DescribeUnknown(name)};
	Json types = Json::MakeArray();
	for (const ComponentType* type : registry.All())
	{
		if (!arguments.Names.empty() && !Contains(arguments.Names, type->Name))
			continue;
		Json out = Json::MakeObject({{"Name", type->Name}, {"Note", type->Description.Note}});
		if (!type->Owner.empty())
			out.Set("Plugin", type->Owner);
		if (arguments.Schemas)
			out.Set("Schema", MakeSchema(type->Description));
		types.Append(std::move(out));
	}
	return Json::MakeObject({{"Types", std::move(types)}});
}

} // namespace

void AddEntityQueries(CommandRegistry& commands, Session& session)
{
	commands.AddQuery<FindArguments>(
		{"Entity.Find", "Find entities",
			"Entities in the order of the outliner, each with its id, name, parent and the names of its components, "
			"and with the Prefab if a copy of one begins there. "
			"Without arguments: the whole scene. Count says how many there are, also beyond Most. While a game is "
			"played it is the game's world that is searched."},
		[&](const FindArguments& arguments) { return FindEntities(session.Shown(), arguments); });
	commands.AddQuery<ReadArguments>(
		{"Entity.Read", "Read entities",
			"Everything about entities: the fields of their components, their children, and InWorld, where they are "
			"with all their parents counted in. Unreadable says why a component could not be understood. Copy says to "
			"which copy of which prefab it belongs. While a game is played these are the values of that moment."},
		[&](const ReadArguments& arguments) { return ReadEntities(session.Shown(), session.Assets(), arguments); });
	commands.AddQuery<TypesArguments>(
		{"Component.Types", "Component types",
			"The components there are, with their fields, types, valid ranges and defaults as a JSON Schema."},
		[&](const TypesArguments& arguments) { return ListTypes(session.Scene().Registry(), arguments); });
}

} // namespace Engine::Editor
