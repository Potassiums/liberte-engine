#include "Editor/Commands/EntityCommands.h"

#include "Engine/World/Transform.h"
#include "Engine/World/World.h"

#include <algorithm>
#include <format>

namespace Engine::Editor
{

namespace
{

constexpr std::string_view s_IndexNote = "Its place among its siblings, from 0. -1: at the end";

struct CreateArguments
{
	std::string Name = "Entity";
	EntityId Parent;
	int Index = -1;
	Json Components = Json::MakeObject({{"Transform", Json::MakeObject()}});
};
void Describe(StructBuilder<CreateArguments>& type)
{
	type.Name("CreateArguments");
	type.Field("Name", &CreateArguments::Name);
	type.Field("Parent", &CreateArguments::Parent, {.Note = "Null: at the top"});
	type.Field("Index", &CreateArguments::Index, {.Note = s_IndexNote, .Min = -1});
	type.Field("Components", &CreateArguments::Components,
		{.Note = "An object: each component's name with its fields. Without it the entity gets a Transform"});
}

struct EntitiesArguments
{
	std::vector<EntityId> Entities;
};
void Describe(StructBuilder<EntitiesArguments>& type)
{
	type.Name("EntitiesArguments").Field("Entities", &EntitiesArguments::Entities, {.IsRequired = true});
}

struct RenameArguments
{
	EntityId Entity;
	std::string Name;
};
void Describe(StructBuilder<RenameArguments>& type)
{
	type.Name("RenameArguments");
	type.Field("Entity", &RenameArguments::Entity, {.IsRequired = true});
	type.Field("Name", &RenameArguments::Name, {.IsRequired = true});
}

struct ReparentArguments
{
	std::vector<EntityId> Entities;
	EntityId Parent;
	int Index = -1;
	bool KeepPlace = true;
};
void Describe(StructBuilder<ReparentArguments>& type)
{
	type.Name("ReparentArguments");
	type.Field("Entities", &ReparentArguments::Entities, {.IsRequired = true});
	type.Field("Parent", &ReparentArguments::Parent, {.Note = "Null: to the top", .IsRequired = true});
	type.Field("Index", &ReparentArguments::Index, {.Note = s_IndexNote, .Min = -1});
	type.Field("KeepPlace", &ReparentArguments::KeepPlace,
		{.Note = "True: it stays where it is in the world and its Transform changes. False: the other way round"});
}

struct ComponentArguments
{
	std::vector<EntityId> Entities;
	std::string Component;
};
void Describe(StructBuilder<ComponentArguments>& type)
{
	type.Name("ComponentArguments");
	type.Field("Entities", &ComponentArguments::Entities, {.IsRequired = true});
	type.Field("Component", &ComponentArguments::Component, {.IsRequired = true});
}

struct AddArguments
{
	std::vector<EntityId> Entities;
	std::string Component;
	Json Fields = Json::MakeObject();
};
void Describe(StructBuilder<AddArguments>& type)
{
	type.Name("AddArguments");
	type.Field("Entities", &AddArguments::Entities, {.IsRequired = true});
	type.Field("Component", &AddArguments::Component, {.IsRequired = true});
	type.Field("Fields", &AddArguments::Fields, {.Note = "An object. Fields left out get their default"});
}

struct SetArguments
{
	std::vector<EntityId> Entities;
	std::string Component;
	Json Values;
};
void Describe(StructBuilder<SetArguments>& type)
{
	type.Name("SetArguments");
	type.Field("Entities", &SetArguments::Entities, {.IsRequired = true});
	type.Field("Component", &SetArguments::Component, {.IsRequired = true});
	type.Field("Values", &SetArguments::Values,
		{.Note = "An object: the path of each field to change with its new value, as in {\"Position.y\": 2, \"Scale\": "
				 "[1, 1, 1]}",
			.IsRequired = true});
}

size_t ToIndex(int index)
{
	return index < 0 ? World::AtEnd : static_cast<size_t>(index);
}

Result<Entity> FindParent(const EditContext& edit, EntityId id)
{
	return id ? edit.Find(id) : Entity::None;
}

Json IdsOf(const World& world, const std::vector<Entity>& entities)
{
	Json ids = Json::MakeArray();
	for (const Entity entity : entities)
		ids.Append(world.IdOf(entity).ToText());
	return ids;
}

// Runs an edit on each of the entities named.
Result<Json> ForEach(
	EditContext& edit, const std::vector<EntityId>& ids, const std::function<Result<void>(Entity)>& run)
{
	for (const EntityId id : ids)
	{
		const Result<Entity> entity = edit.Find(id);
		if (!entity)
			return entity.GetError();
		if (const Result<void> good = run(*entity); !good)
			return good.GetError();
	}
	return Json::MakeObject();
}

Result<Json> Create(EditContext& edit, const CreateArguments& arguments)
{
	const Result<Entity> parent = FindParent(edit, arguments.Parent);
	if (!parent)
		return parent.GetError();
	if (!arguments.Components.IsObject())
		return arguments.Components.ErrorHere(
			std::format("Entity.Create.Components has to be an object, not {}", arguments.Components.DescribeValue()));
	const Result<Entity> entity = edit.Create(arguments.Name, *parent, ToIndex(arguments.Index));
	if (!entity)
		return entity.GetError();
	for (const Json::Member& component : arguments.Components.AsObject())
		if (const Result<void> good = edit.AddComponent(*entity, component.Name, component.Value); !good)
			return good.GetError();
	return Json::MakeObject({{"Entity", edit.Scene().IdOf(*entity).ToText()}});
}

Result<Json> Delete(EditContext& edit, const EntitiesArguments& arguments)
{
	const Result<std::vector<Entity>> entities = edit.FindTopmost(arguments.Entities);
	if (!entities)
		return entities.GetError();
	for (const Entity entity : *entities)
		edit.Delete(entity);
	return Json::MakeObject();
}

Result<Json> Rename(EditContext& edit, const RenameArguments& arguments)
{
	return ForEach(edit, {arguments.Entity}, [&](Entity entity) { return edit.Rename(entity, arguments.Name); });
}

Result<Json> Duplicate(EditContext& edit, const EntitiesArguments& arguments)
{
	const Result<std::vector<Entity>> entities = edit.FindTopmost(arguments.Entities);
	if (!entities)
		return entities.GetError();
	std::vector<Entity> copies;
	for (const Entity entity : *entities)
		copies.push_back(edit.Duplicate(entity));
	return Json::MakeObject({{"Entities", IdsOf(edit.Scene(), copies)}});
}

// The place for the first of them such that, once all have been put there, `wanted` others stand before them. Those
// that still stand among the others don't count, because they will be taken out. The first itself is taken out already.
size_t PlaceForFirst(const World& world, const std::vector<Entity>& moved, Entity parent, int wanted)
{
	size_t place = 0;
	for (const Entity sibling : world.ChildrenOf(parent))
	{
		if (sibling == moved.front())
			continue;
		const bool stays = std::ranges::find(moved, sibling) == moved.end();
		if (stays && wanted-- == 0)
			break;
		place++;
	}
	return place;
}

Result<Json> Reparent(EditContext& edit, const ReparentArguments& arguments)
{
	const Result<std::vector<Entity>> entities = edit.FindTopmost(arguments.Entities);
	if (!entities)
		return entities.GetError();
	const Result<Entity> parent = FindParent(edit, arguments.Parent);
	if (!parent)
		return parent.GetError();

	const World& world = edit.Scene();
	const mat4 toWorld = *parent == Entity::None ? mat4(1.0f) : WorldMatrix(world, *parent);
	const bool isFlat = std::abs(glm::determinant(mat3(toWorld))) < 1e-30f;
	Entity previous = Entity::None;
	for (const Entity entity : *entities)
	{
		const bool isSameParent = world.ParentOf(entity) == *parent;
		size_t index = World::AtEnd;
		if (arguments.Index >= 0)
		{
			index = previous == Entity::None ? PlaceForFirst(world, *entities, *parent, arguments.Index)
											 : world.IndexOf(previous) + 1;
			if (previous != Entity::None && isSameParent && world.IndexOf(entity) < index)
				index--; // Taking it out moves the others up.
		}
		const mat4 before = WorldMatrix(world, entity);
		if (const Result<void> good = edit.Move(entity, *parent, index); !good)
			return good.GetError();
		previous = entity;
		if (!arguments.KeepPlace || isSameParent || !world.Has<Transform>(entity))
			continue;
		if (isFlat)
			return Error{std::format("\"{}\" cannot keep its place, because \"{}\" is scaled to nothing. With "
									 "KeepPlace false it can go there",
				world.NameOf(entity), world.NameOf(*parent))};
		const Placement local = FromMatrix(glm::inverse(toWorld) * before);
		edit.SetComponent(entity, Transform{local.Position, local.Rotation, local.Scale});
	}
	return Json::MakeObject();
}

Result<Json> Add(EditContext& edit, const AddArguments& arguments)
{
	return ForEach(edit, arguments.Entities,
		[&](Entity entity) { return edit.AddComponent(entity, arguments.Component, arguments.Fields); });
}

Result<Json> Remove(EditContext& edit, const ComponentArguments& arguments)
{
	return ForEach(
		edit, arguments.Entities, [&](Entity entity) { return edit.RemoveComponent(entity, arguments.Component); });
}

Result<Json> Set(EditContext& edit, const SetArguments& arguments)
{
	if (!arguments.Values.IsObject())
		return arguments.Values.ErrorHere(
			std::format("Component.Set.Values has to be an object with paths and values, not {}",
				arguments.Values.DescribeValue()));
	return ForEach(edit, arguments.Entities,
		[&](Entity entity) { return edit.SetFields(entity, arguments.Component, arguments.Values); });
}

} // namespace

void AddEntityCommands(CommandRegistry& commands)
{
	commands.AddEdit<CreateArguments>(
		{"Entity.Create", "Create entity", "Adds an entity and returns its id as Entity."}, Create);
	commands.AddEdit<EntitiesArguments>(
		{"Entity.Delete", "Delete", "Removes entities with everything below them."}, Delete);
	commands.AddEdit<RenameArguments>({"Entity.Rename", "Rename", "Gives an entity another name."}, Rename);
	commands.AddEdit<ReparentArguments>(
		{"Entity.Reparent", "Move in the tree",
			"Puts entities below another one, or to another place among their siblings."},
		Reparent);
	commands.AddEdit<EntitiesArguments>(
		{"Entity.Duplicate", "Duplicate",
			"Copies entities with everything below them, each copy right after its original, and returns the copies' "
			"ids as Entities. References among what is copied lead to the copies."},
		Duplicate);
	commands.AddEdit<AddArguments>({"Component.Add", "Add component", "Gives each of the entities a component."}, Add);
	commands.AddEdit<ComponentArguments>(
		{"Component.Remove", "Remove component", "Takes a component off each of the entities."}, Remove);
	commands.AddEdit<SetArguments>(
		{"Component.Set", "Change component", "Changes fields of a component on each of the entities, all or none."},
		Set);
}

} // namespace Engine::Editor
