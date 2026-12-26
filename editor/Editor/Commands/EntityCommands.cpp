#include "Editor/Commands/EntityCommands.h"

#include "Editor/GameInterface/InterfaceMap.h"
#include "Engine/Animation/AnimationPlayer.h"
#include "Engine/World/Transform.h"
#include "Engine/World/World.h"

#include <algorithm>
#include <format>
#include <unordered_map>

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
		{.Note = "True: it stays where it is in the world, or on the screen, and its Transform or Box changes. False: "
				 "the other way round"});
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

struct EntityPlacement
{
	EntityId Entity;
	Json Position, Rotation, Scale;
};
void Describe(StructBuilder<EntityPlacement>& type)
{
	type.Name("EntityPlacement");
	type.Field("Entity", &EntityPlacement::Entity, {.IsRequired = true});
	type.Field("Position", &EntityPlacement::Position, {.Note = "[x, y, z] in metres"});
	type.Field("Rotation", &EntityPlacement::Rotation, {.Note = "[x, y, z] in degrees, or a quaternion [x, y, z, w]"});
	type.Field("Scale", &EntityPlacement::Scale, {.Note = "[x, y, z]"});
}

struct PlaceArguments
{
	std::vector<EntityPlacement> Entities;
	bool InWorld = true;
};
void Describe(StructBuilder<PlaceArguments>& type)
{
	type.Name("PlaceArguments");
	type.Field("Entities", &PlaceArguments::Entities,
		{.Note = "Each with what is to change; what is left out or null stays as it is", .IsRequired = true});
	type.Field("InWorld", &PlaceArguments::InWorld,
		{.Note = "True: as seen from the world, whatever their parents are. False: relative to the parent"});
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
	const Result<std::vector<Entity>> copies = edit.Duplicate(*entities);
	if (!copies)
		return copies.GetError();
	return Json::MakeObject({{"Entities", IdsOf(edit.Scene(), *copies)}});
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

Result<Json> Reparent(EditContext& edit, const ReparentArguments& arguments, AnimationPlayer& animations)
{
	const Result<std::vector<Entity>> entities = edit.FindTopmost(arguments.Entities);
	if (!entities)
		return entities.GetError();
	const Result<Entity> parent = FindParent(edit, arguments.Parent);
	if (!parent)
		return parent.GetError();

	const World& world = edit.Scene();
	const mat4 toWorld = *parent == Entity::None ? mat4(1.0f) : WorldMatrix(world, *parent, animations);
	const bool isFlat = std::abs(glm::determinant(mat3(toWorld))) < 1e-30f;
	std::vector<std::pair<Entity, BoxSpot>> boxes; // Where they lay.
	if (arguments.KeepPlace && world.HasAny<Box>())
	{
		const InterfaceMap map(world, edit.Assets().Kept<TextBook>());
		for (const Entity entity : *entities)
			if (const std::optional<BoxSpot> spot = map.SpotOf(entity); spot && world.ParentOf(entity) != *parent)
				boxes.emplace_back(entity, *spot);
	}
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
		const mat4 before = WorldMatrix(world, entity, animations);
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
	if (!boxes.empty())
	{
		const InterfaceMap map(world, edit.Assets().Kept<TextBook>());
		for (const auto& [entity, spot] : boxes)
			edit.SetComponent(entity, map.PutTo(entity, spot));
	}
	return Json::MakeObject();
}

template <class T>
Result<void> ReadPart(const Json& json, const char* name, T& out)
{
	if (json.IsNull())
		return {};
	Result<T> value = FromJson<T>(json, std::string("Entity.Place.Entities.") + name);
	if (!value)
		return value.GetError();
	out = value.Take();
	return {};
}

Result<Json> Place(EditContext& edit, const PlaceArguments& arguments, AnimationPlayer& animations)
{
	const World& world = edit.Scene();
	std::unordered_map<Entity, const EntityPlacement*> wanted;
	for (const EntityPlacement& placement : arguments.Entities)
	{
		const Result<Entity> entity = edit.Find(placement.Entity);
		if (!entity)
			return entity.GetError();
		if (!world.Has<Transform>(*entity))
			return Error{std::format("\"{}\" has no Transform. Component.Add gives it one", world.NameOf(*entity))};
		mat4 joint;
		if (animations.FindJoint(world, *entity, joint) != Entity::None)
		{
			if (!world.TryGet<JointAttachment>(*entity)->SkipRotation)
				return Error{std::format("\"{}\" hangs on a joint and is where that is, whatever its Transform says. "
										 "What is below it can be placed",
					world.NameOf(*entity))};
			if (!placement.Position.IsNull())
				return Error{std::format("\"{}\" hangs on a joint and is where that is, whatever its Transform says. "
										 "With SkipRotation its Rotation and Scale can be set, but no Position",
					world.NameOf(*entity))};
		}
		if (!wanted.emplace(*entity, &placement).second)
			return Error{std::format("\"{}\" is named twice", world.NameOf(*entity))};
	}
	for (const Entity entity : world.InOrder()) // Parents first: where the others are depends on them.
	{
		const auto found = wanted.find(entity);
		if (found == wanted.end())
			continue;
		const EntityPlacement& placement = *found->second;
		Transform local = *world.TryGet<Transform>(entity);
		const Entity parent = arguments.InWorld ? world.ParentOf(entity) : Entity::None;
		const mat4 toWorld = parent == Entity::None ? mat4(1.0f) : WorldMatrix(world, parent, animations);
		if (glm::determinant(mat3(toWorld)) == 0)
			return Error{std::format("\"{}\" cannot be placed in the world, because \"{}\" is scaled to nothing",
				world.NameOf(entity), world.NameOf(parent))};
		const mat4 matrix = MultiplyPlaces(toWorld, LocalMatrix(local));
		const Placement before =
			parent == Entity::None ? Placement{local.Position, local.Rotation, local.Scale} : FromMatrix(matrix);
		Placement place = before;
		for (const Result<void>& good : {ReadPart(placement.Position, "Position", place.Position),
				 ReadPart(placement.Rotation, "Rotation", place.Rotation),
				 ReadPart(placement.Scale, "Scale", place.Scale)})
			if (!good)
				return good.GetError();
		if (parent != Entity::None)
		{
			// By how it changes: a parent that is stretched one way leaves its children no exact placement in the
			// world, and what is put where it is already must not jump.
			const mat4 toLocal = glm::inverse(toWorld);
			place.Position = vec3(toLocal * vec4(place.Position, 1));
			const quat turn = place.Rotation * glm::conjugate(before.Rotation);
			place.Rotation = FromMatrix(toLocal * glm::mat4_cast(turn) * mat4(mat3(matrix))).Rotation;
			for (int axis = 0; axis < 3; axis++)
				place.Scale[axis] = before.Scale[axis] != 0
										? local.Scale[axis] * (place.Scale[axis] / before.Scale[axis])
										: place.Scale[axis] / glm::length(vec3(toWorld[axis]));
		}
		// Only what is asked for, so that nothing else changes a little by the way through the world and back.
		if (!placement.Position.IsNull())
			local.Position = place.Position;
		if (!placement.Rotation.IsNull())
			local.Rotation = place.Rotation;
		if (!placement.Scale.IsNull())
			local.Scale = place.Scale;
		edit.SetComponent(entity, local);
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

void AddEntityCommands(CommandRegistry& commands, AnimationPlayer& animations)
{
	commands.AddEdit<CreateArguments>(
		{"Entity.Create", "Create entity", "Adds an entity and returns its id as Entity."}, Create);
	commands.AddEdit<EntitiesArguments>(
		{"Entity.Delete", "Delete", "Removes entities with everything below them."}, Delete);
	commands.AddEdit<RenameArguments>({"Entity.Rename", "Rename", "Gives an entity another name."}, Rename);
	commands.AddEdit<ReparentArguments>(
		{"Entity.Reparent", "Move in the tree",
			"Puts entities below another one, or to another place among their siblings."},
		[&](EditContext& edit, const ReparentArguments& arguments) { return Reparent(edit, arguments, animations); });
	commands.AddEdit<PlaceArguments>(
		{"Entity.Place", "Place",
			"Moves, turns and scales entities, each in its own way. For the same change to all of them there is "
			"Component.Set. Entity.Read says as InWorld where they are."},
		[&](EditContext& edit, const PlaceArguments& arguments) { return Place(edit, arguments, animations); });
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
