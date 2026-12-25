#include "Editor/Commands/PrefabCommands.h"

#include "Editor/Commands/Answers.h"
#include "Editor/Session.h"
#include "Engine/Core/File.h"
#include "Engine/Reflect/Value.h"
#include "Engine/World/Scene.h"
#include "Engine/World/Transform.h"

#include <algorithm>
#include <format>

namespace Engine::Editor
{

namespace
{

struct CreateArguments
{
	EntityId Entity;
	std::string Path;
};
void Describe(StructBuilder<CreateArguments>& type)
{
	type.Name("CreateArguments");
	type.Field("Entity", &CreateArguments::Entity, {.Note = "With everything below it", .IsRequired = true});
	type.Field("Path", &CreateArguments::Path,
		{.Note = "Of the new file, from the project's folder: Prefabs/Lamp.prefab", .IsRequired = true});
}

struct PlaceArguments
{
	AssetId Prefab;
	std::string Name;
	EntityId Parent;
	vec3 Position{0.0f};
	quat Rotation{1.0f, 0.0f, 0.0f, 0.0f};
};
void Describe(StructBuilder<PlaceArguments>& type)
{
	type.Name("PlaceArguments");
	type.Field("Prefab", &PlaceArguments::Prefab, {.IsRequired = true, .AssetKind = Prefab::s_AssetKind});
	type.Field("Name", &PlaceArguments::Name, {.Note = "Empty: the prefab's"});
	type.Field("Parent", &PlaceArguments::Parent, {.Note = "Null: at the top"});
	type.Field("Position", &PlaceArguments::Position, {.Unit = "m"});
	type.Field("Rotation", &PlaceArguments::Rotation);
}

struct EntityArguments
{
	EntityId Entity;
};
void Describe(StructBuilder<EntityArguments>& type)
{
	type.Name("EntityArguments");
	type.Field("Entity", &EntityArguments::Entity,
		{.Note = "The copy's first entity, or for what is different about one part that part", .IsRequired = true});
}

struct ChooseArguments
{
	EntityId Entity;
	std::string Component, Field;
	EntityId Part;
};
void Describe(StructBuilder<ChooseArguments>& type)
{
	type.Name("ChooseArguments");
	type.Field("Entity", &ChooseArguments::Entity,
		{.Note = "The copy's first entity: all that is different about the copy. A part: what is different about that "
				 "one",
			.IsRequired = true});
	type.Field("Component", &ChooseArguments::Component, {.Note = "Only that of the entity. Empty: everything"});
	type.Field("Field", &ChooseArguments::Field,
		{.Note =
				"Only that of the component, as in Color. Empty: all of it. Name without a component: only the name of "
				"a part"});
	type.Field("Part", &ChooseArguments::Part,
		{.Note = "Only that this part was deleted, which Prefab.Changes names by its id in the prefab. With the copy's "
				 "first entity as Entity"});
}

struct UnpackArguments
{
	EntityId Entity;
	bool All = false;
};
void Describe(StructBuilder<UnpackArguments>& type)
{
	type.Name("UnpackArguments");
	type.Field("Entity", &UnpackArguments::Entity, {.Note = "The copy's first entity", .IsRequired = true});
	type.Field("All", &UnpackArguments::All,
		{.Note = "False: copies of other prefabs that were in it go on as such. True: they are unpacked as well"});
}

// ---------------------------------------------------------------------------------------------------------------------

Error IsPartOf(const World& world, Entity part, Entity copy)
{
	return Error{std::format(
		"\"{}\" is only a part of \"{}\", which is the copy of a prefab", world.NameOf(part), world.NameOf(copy))};
}

// The first entity of a copy whose prefab can be read.
Result<Entity> FindWholeCopy(const EditContext& edit, EntityId id)
{
	const Result<Entity> entity = edit.Find(id);
	if (!entity)
		return entity;
	const World& world = edit.Scene();
	const Entity copy = FindCopy(world, *entity);
	if (copy == Entity::None)
		return Error{std::format("\"{}\" is no copy of a prefab", world.NameOf(*entity))};
	if (copy != *entity)
		return IsPartOf(world, *entity, copy);
	return copy;
}

// A scene that is open may still show copies of a prefab whose file is gone.
Result<void> CheckContent(const EditContext& edit, Entity copy, bool needsFile)
{
	const PrefabLink& link = *edit.Scene().LinkOf(copy);
	if (link.Content && !needsFile)
		return {};
	const Result<std::shared_ptr<const PrefabContent>> content = edit.Prefabs().Get(link.Prefab);
	if (link.Content && content)
		return {};
	return Error{std::format("the prefab of \"{}\" cannot be read{}", edit.Scene().NameOf(copy),
		content ? "" : ": " + content.GetError().Describe())};
}

// Runs over all references to entities in a component of each of these.
void EachReference(World& world, const std::vector<Entity>& entities,
	const std::function<void(Entity entity, const ComponentType& type, EntityId& id)>& run)
{
	for (const ComponentType* type : world.Registry().All())
		if (CanNameEntities(type->Description))
			for (const Entity entity : entities)
				if (void* component = world.TryGet(entity, *type))
					ForEachEntityId(type->Description, component, [&](EntityId& id) { run(entity, *type, id); });
}

// What leads out of a prefab leads nowhere. Returns where that was, for people.
std::vector<std::string> ClearForeign(World& content)
{
	std::vector<std::string> cleared;
	EachReference(content, content.InOrder(),
		[&](Entity entity, const ComponentType& type, EntityId& id)
		{
			if (!id || content.Find(id) != Entity::None)
				return;
			id = {};
			std::string place = std::format("{} of \"{}\"", type.Name, content.NameOf(entity));
			if (std::ranges::find(cleared, place) == cleared.end())
				cleared.push_back(std::move(place));
		});
	return cleared;
}

// Copies entities of a scene into a prefab, with those that are copies of others. `idOf` gives each its id there.
Entity CopyInto(World& content, const World& scene, Entity entity, Entity parent,
	const std::function<EntityId(EntityId id)>& idOf, EntityId key)
{
	const auto flip = [&](EntityId id) { return EntityId{id.Value ^ key.Value}; };
	const Entity copied = content.CopyFrom(scene, entity, parent, idOf);
	for (const Entity each : scene.InOrder(entity))
		if (const PrefabLink* const link = scene.LinkOf(each))
		{
			PrefabLink inner = *link;
			inner.Key = flip(link->Key);
			inner.Kept.Attached.clear();
			for (const auto& [id, part] : link->Kept.Attached)
				inner.Kept.Attached[flip(id)] = part;
			content.SetLink(content.Find(idOf(scene.IdOf(each))), std::make_shared<PrefabLink>(std::move(inner)));
		}
	return copied;
}

Json ToList(const std::vector<std::string>& texts)
{
	Json list = Json::MakeArray();
	for (const std::string& text : texts)
		list.Append(text);
	return list;
}

// ---------------------------------------------------------------------------------------------------------------------

Result<Json> Create(EditContext& edit, const CreateArguments& arguments)
{
	const Result<Entity> entity = edit.Find(arguments.Entity);
	if (!entity)
		return entity.GetError();
	const World& world = edit.Scene();
	if (const Entity copy = FindCopy(world, *entity); copy != Entity::None && copy != *entity)
		return IsPartOf(world, *entity, copy);
	if (PathFromUtf8(arguments.Path).extension() != ".prefab")
		return Error{"the name of a prefab's file has to end in .prefab", arguments.Path};

	// The ids are such that those in the scene stay as they are, now that it is a copy.
	const EntityId rootId = world.IdOf(*entity), newId = EntityId::Make();
	const auto idOf = [&](EntityId id) { return id == rootId ? newId : EntityId{id.Value ^ rootId.Value}; };
	auto entities = std::make_unique<World>(world.Registry());
	const Entity root = CopyInto(*entities, world, *entity, Entity::None, idOf, rootId);
	if (Transform* transform = entities->TryGet<Transform>(root))
		*transform = {.Scale = transform->Scale};
	const std::vector<std::string> cleared = ClearForeign(*entities);
	AnyValue content(TypeOf<Prefab>());
	*static_cast<Prefab*>(content.Data()) = SavePrefab(*entities);
	const Result<AssetId> prefab = edit.Assets().Create(arguments.Path, content);
	if (!prefab)
		return prefab.GetError();

	const auto same = std::make_shared<PrefabContent>();
	same->Id = *prefab;
	same->Root = root;
	same->Entities = std::move(entities);
	PrefabLink link{*prefab, rootId, same, {}};
	// Also of what the entity itself was a copy of. Otherwise what the scene had put below it would go with the new
	// link when this is undone, as parts do.
	for (const Entity each : world.InOrder(*entity))
		if (world.LinkOf(each))
			if (const Result<std::vector<Error>> good = edit.SetCopy(each, {}); !good)
				return good.GetError();
	link.Kept = ReadChanges(world, *entity, link);
	link.Content = nullptr;
	if (const Result<std::vector<Error>> good = edit.SetCopy(*entity, link); !good)
		return good.GetError();
	return Json::MakeObject({{"Prefab", prefab->ToText()}, {"OnlyInScene", ToList(cleared)}});
}

Result<Json> Place(EditContext& edit, const PlaceArguments& arguments, AssetId open)
{
	const Result<std::shared_ptr<const PrefabContent>> content = edit.Prefabs().Get(arguments.Prefab);
	if (!content)
		return content.GetError();
	if (open && (arguments.Prefab == open || Uses(*(*content)->Entities, open)))
		return Error{std::format("the prefab {} would contain itself", edit.Assets().Find(open)->Name)};
	Entity parent = Entity::None;
	if (arguments.Parent)
	{
		const Result<Entity> found = edit.Find(arguments.Parent);
		if (!found)
			return found.GetError();
		parent = *found;
	}
	const Result<Entity> root = edit.Create(arguments.Name.empty() ? (*content)->Name : arguments.Name, parent);
	if (!root)
		return root.GetError();
	const EntityId id = edit.Scene().IdOf(*root);
	PrefabLink link{arguments.Prefab, id, nullptr, {}};
	link.Kept.Place =
		Json::MakeObject({{"Position", ToJson(arguments.Position)}, {"Rotation", ToJson(arguments.Rotation)}});
	const Result<std::vector<Error>> made = edit.SetCopy(*root, link);
	if (!made)
		return made.GetError();
	std::vector<Error> problems = (*content)->Problems;
	problems.insert(problems.end(), made->begin(), made->end());
	return Json::MakeObject({{"Entity", id.ToText()}, {"Problems", ToAnswer(problems)}});
}

// ---------------------------------------------------------------------------------------------------------------------

// The entities of the scene that lie directly below one of the copy, in the order of the outliner.
std::vector<Entity> FindNew(const World& world, Entity copy)
{
	std::vector<Entity> found;
	for (const Entity entity : world.InOrder(copy))
		if (entity != copy && FindCopy(world, entity) != copy && FindCopy(world, world.ParentOf(entity)) == copy)
			found.push_back(entity);
	return found;
}

class ChangeLister
{
public:
	ChangeLister(const World& world, Entity copy)
		: m_World(world),
		  m_Copy(copy),
		  m_Link(*world.LinkOf(copy))
	{
	}

	void Add(EntityId part, const EntityChanges& changes)
	{
		const World* const prefab = m_Link.Content ? m_Link.Content->Entities.get() : nullptr;
		const Entity original = !prefab ? Entity::None : part ? prefab->Find(part) : m_Link.Content->Root;
		const Entity entity = !part                      ? m_Copy
							  : original == Entity::None ? Entity::None
														 : FindPart(m_World, m_Copy, original);
		const auto add = [&](const char* kind, std::initializer_list<Json::Member> more)
		{
			Json one = Json::MakeObject(
				{{"Kind", kind}, {"Entity", entity == Entity::None ? Json() : Json(m_World.IdOf(entity).ToText())},
					{"Name", entity == Entity::None ? Json() : Json(m_World.NameOf(entity))}});
			if (part)
				one.Set("Part", part.ToText());
			for (const Json::Member& member : more)
				one.Set(member.Name, member.Value);
			m_All.Append(std::move(one));
		};
		if (!changes.Name.empty())
			add("Name", {{"Value", changes.Name},
							{"Original", original == Entity::None ? Json() : Json(prefab->NameOf(original))}});
		for (const auto& [name, data] : changes.Changed)
			for (const Json::Member& field : data.Fields.AsObject())
				add("Value", {{"Component", name}, {"Field", field.Name}, {"Value", field.Value},
								 {"Original", ReadOriginal(original, name, field.Name)}});
		for (const auto& [name, data] : changes.Added)
			add("Added", {{"Component", name}});
		for (const std::string& name : changes.Removed)
			add("Removed", {{"Component", name}});
	}
	void AddDeleted(EntityId part)
	{
		const Entity original = m_Link.Content ? m_Link.Content->Entities->Find(part) : Entity::None;
		m_All.Append(Json::MakeObject({{"Kind", "Deleted"}, {"Entity", Json()},
			{"Name", original == Entity::None ? Json() : Json(m_Link.Content->Entities->NameOf(original))},
			{"Part", part.ToText()}}));
	}
	void AddNew(Entity entity)
	{
		m_All.Append(Json::MakeObject(
			{{"Kind", "New"}, {"Entity", m_World.IdOf(entity).ToText()}, {"Name", m_World.NameOf(entity)}}));
	}
	Json Take() { return std::exchange(m_All, {}); }

private:
	Json ReadOriginal(Entity original, const std::string& component, const std::string& field) const
	{
		const ComponentType* const type = m_World.Registry().Find(component);
		const void* const value =
			type && original != Entity::None ? m_Link.Content->Entities->TryGet(original, *type) : nullptr;
		if (!value)
			return {};
		AnyValue copy(type->Description, value);
		const Result<ValueRef> at = FindValue(type->Description, copy.Data(), field, component);
		return at ? ToJson(*at->ValueType, at->Value) : Json();
	}

	const World& m_World;
	Entity m_Copy;
	const PrefabLink& m_Link;
	Json m_All = Json::MakeArray();
};

Result<Json> ReadCopy(const World& world, const EntityArguments& arguments)
{
	const Entity entity = world.Find(arguments.Entity);
	if (entity == Entity::None)
		return Error{std::format("there is no entity with the id {}", arguments.Entity.ToText())};
	const Entity copy = FindCopy(world, entity);
	if (copy == Entity::None)
		return Error{std::format("\"{}\" is no copy of a prefab", world.NameOf(entity))};
	const PrefabLink& link = *world.LinkOf(copy);
	ChangeLister list(world, copy);
	if (entity != copy)
		list.Add(world.LinkOf(copy)->Content->Entities->IdOf(FindOriginal(world, copy, entity)),
			ReadChangesOf(world, copy, entity));
	else
	{
		CopyChanges changes = ReadChanges(world, copy, link);
		list.Add({}, changes.Root);
		// In the order of the outliner, and after them what is remembered of parts that the prefab does not have now.
		std::vector<EntityId> order;
		if (link.Content)
			for (const Entity original : link.Content->Entities->InOrder())
				order.push_back(link.Content->Entities->IdOf(original));
		for (const EntityId part : order)
			if (const auto change = changes.Parts.extract(part))
				list.Add(part, change.mapped());
		for (const auto& [part, change] : changes.Parts)
			list.Add(part, change);
		for (const EntityId part : order)
			if (changes.Without.erase(part))
				list.AddDeleted(part);
		for (const EntityId part : changes.Without)
			list.AddDeleted(part);
		for (const Entity each : FindNew(world, copy))
			list.AddNew(each);
	}
	return Json::MakeObject(
		{{"Copy", world.IdOf(copy).ToText()}, {"Prefab", link.Prefab.ToText()}, {"Changes", list.Take()}});
}

// ---------------------------------------------------------------------------------------------------------------------

struct Choice
{
	Entity Copy = Entity::None;
	CopyChanges Taken;       // Of what is different about it now.
	CopyChanges Rest;        // What else is.
	CopyChanges Kept;        // The same of what comparing does not show.
	std::vector<Entity> New; // Entities of the scene that shall go into the prefab.
};

bool Touches(const std::string& path, const std::string& other)
{
	return LeadsInto(path, other) || LeadsInto(other, path);
}

// Takes what is meant out of `from`.
EntityChanges TakeOut(EntityChanges& from, const std::string& component, const std::string& field)
{
	if (component.empty() && field.empty())
		return std::exchange(from, {});
	EntityChanges out;
	if (component.empty())
	{
		out.Name = std::exchange(from.Name, {});
		return out;
	}
	if (const auto changed = from.Changed.find(component); changed != from.Changed.end())
	{
		ComponentData taken{changed->second.Version, Json::MakeObject()}, rest = taken;
		for (const Json::Member& each : changed->second.Fields.AsObject())
			(field.empty() || Touches(each.Name, field) ? taken : rest).Fields.Set(each.Name, each.Value);
		if (!taken.Fields.AsObject().empty())
			out.Changed[component] = std::move(taken);
		if (rest.Fields.AsObject().empty())
			from.Changed.erase(changed);
		else
			changed->second = std::move(rest);
	}
	if (!field.empty())
		return out;
	if (auto added = from.Added.extract(component))
		out.Added.insert(std::move(added));
	if (auto removed = from.Removed.extract(component))
		out.Removed.insert(std::move(removed));
	return out;
}

Result<Choice> Choose(const EditContext& edit, const ChooseArguments& arguments)
{
	const Result<Entity> entity = edit.Find(arguments.Entity);
	if (!entity)
		return entity.GetError();
	const World& world = edit.Scene();
	Choice out{.Copy = FindCopy(world, *entity)};
	const bool isNew = out.Copy == Entity::None && world.ParentOf(*entity) != Entity::None;
	if (isNew)
		out.Copy = FindCopy(world, world.ParentOf(*entity));
	if (out.Copy == Entity::None)
		return Error{std::format("\"{}\" belongs to no copy of a prefab", world.NameOf(*entity))};
	if (const Result<void> good = CheckContent(edit, out.Copy, true); !good)
		return good.GetError();
	const bool isName = arguments.Component.empty() && arguments.Field == "Name";
	if (arguments.Component.empty() && !arguments.Field.empty() && !isName)
		return Error{"with a Field its Component has to be named"};
	const PrefabLink& link = *world.LinkOf(out.Copy);
	const World& prefab = *link.Content->Entities;
	out.Rest = ReadChanges(world, out.Copy, link);
	out.Kept = link.Kept;
	if (isNew)
	{
		out.New.push_back(*entity);
		return out;
	}
	if (arguments.Part)
	{
		if (*entity != out.Copy)
			return IsPartOf(world, *entity, out.Copy);
		if (!out.Rest.Without.erase(arguments.Part))
			return Error{
				std::format("of \"{}\" no part {} was deleted", world.NameOf(*entity), arguments.Part.ToText())};
		out.Taken.Without.insert(arguments.Part);
		out.Kept.Without.erase(arguments.Part);
		return out;
	}
	if (*entity == out.Copy && arguments.Component.empty() && !isName)
	{
		out.Taken.Root = std::exchange(out.Rest.Root, {});
		out.Kept.Root = {};
		out.New = FindNew(world, out.Copy);
		// What the prefab does not have now cannot go into it, and stays.
		const auto take = [&](EntityId id) { return prefab.Find(id) != Entity::None; };
		for (auto part = out.Rest.Parts.begin(); part != out.Rest.Parts.end();)
			if (const auto next = std::next(part); take(part->first))
			{
				out.Kept.Parts.erase(part->first);
				out.Taken.Parts.insert(out.Rest.Parts.extract(part));
				part = next;
			}
			else
				part = next;
		for (const EntityId id : std::set(out.Rest.Without))
			if (take(id))
			{
				out.Rest.Without.erase(id);
				out.Kept.Without.erase(id);
				out.Taken.Without.insert(id);
			}
		return out;
	}
	const bool isRoot = *entity == out.Copy;
	const EntityId part = prefab.IdOf(FindOriginal(world, out.Copy, *entity));
	const auto of = [&](CopyChanges& changes) -> EntityChanges& { return isRoot ? changes.Root : changes.Parts[part]; };
	const bool isAdded = of(out.Rest).Added.contains(arguments.Component);
	EntityChanges taken = TakeOut(of(out.Rest), arguments.Component, arguments.Field);
	if (taken.IsEmpty() && isName)
		return Error{isRoot ? "the name of a copy's first entity is always its own"
							: std::format("\"{}\" has the name it has in the prefab", world.NameOf(*entity))};
	if (taken.IsEmpty() && !arguments.Component.empty())
		return Error{
			isAdded ? std::format("the {0} of \"{1}\" is all its own, so no field of it can be chosen. Leave out Field",
						  arguments.Component, world.NameOf(*entity))
					: std::format("{}{} of \"{}\" is as in the prefab. Prefab.Changes lists what is not",
						  arguments.Component, arguments.Field.empty() ? "" : "." + arguments.Field,
						  world.NameOf(*entity))};
	of(out.Taken) = std::move(taken);
	TakeOut(of(out.Kept), arguments.Component, arguments.Field);
	for (CopyChanges* changes : {&out.Rest, &out.Taken, &out.Kept})
		std::erase_if(changes->Parts, [](const auto& each) { return each.second.IsEmpty(); });
	return out;
}

Result<Json> RevertChanges(EditContext& edit, const ChooseArguments& arguments)
{
	Result<Choice> choice = Choose(edit, arguments);
	if (!choice)
		return choice.GetError();
	const World& world = edit.Scene();
	if (choice->Copy != FindCopy(world, *edit.Find(arguments.Entity)))
		return Error{std::format("\"{}\" was put there by the scene, so the prefab has nothing in its place. "
								 "Entity.Delete removes it",
			world.NameOf(*edit.Find(arguments.Entity)))};
	const PrefabLink& link = *world.LinkOf(choice->Copy);
	const bool isWhole = arguments.Entity == world.IdOf(choice->Copy) && arguments.Component.empty() &&
						 arguments.Field.empty() && !arguments.Part;
	if (isWhole) // Also what is remembered about parts that the prefab does not have now.
	{
		choice->Rest.Parts.clear();
		choice->Rest.Without.clear();
	}
	const Result<std::vector<Error>> made =
		edit.SetCopy(choice->Copy, PrefabLink{link.Prefab, link.Key, nullptr, std::move(choice->Rest)});
	if (!made)
		return made.GetError();
	return Json::MakeObject();
}

// Changes an entity of the prefab itself. What does not fit goes to `rest`.
void ChangeOriginal(World& prefab, Entity entity, const EntityChanges& changes, EntityChanges& rest)
{
	if (!changes.Name.empty())
		prefab.SetName(entity, changes.Name);
	for (const std::string& name : changes.Removed)
		prefab.Remove(entity, name);
	for (const auto& [name, data] : changes.Added)
		static_cast<void>(prefab.Write(entity, name, data)); // Nobody understands it here either, if that fails.
	for (const auto& [name, data] : changes.Changed)
	{
		const ComponentType* const type = prefab.Registry().Find(name);
		void* const component = type ? prefab.TryGet(entity, *type) : nullptr;
		std::vector<Error> problems;
		const Json left = component && data.Version == type->Description.Version
							  ? SetWhatFits(type->Description, component, data.Fields, name, problems)
							  : data.Fields;
		if (left.AsObject().empty())
			continue;
		ComponentData& kept = rest.Changed.insert({name, {data.Version, Json::MakeObject()}}).first->second;
		for (const Json::Member& field : left.AsObject())
			kept.Fields.Set(field.Name, field.Value);
	}
}

// Puts an entity of the scene that lies below one of the copy into the prefab, at the same place.
void AddToPrefab(World& prefab, const World& world, Entity copy, Entity entity)
{
	const PrefabLink& link = *world.LinkOf(copy);
	const EntityId rootId = world.IdOf(copy);
	const World& before = *link.Content->Entities;
	const auto idOf = [&](EntityId id) { return id == rootId ? before.IdOf(link.Content->Root) : link.Flip(id); };
	const Entity parent = prefab.Find(idOf(world.IdOf(world.ParentOf(entity))));
	CopyInto(prefab, world, entity, parent, idOf, link.Key);
	// They and the copy's own parts may name each other, by the ids they have in the scene.
	EachReference(prefab, prefab.InOrder(),
		[&](Entity, const ComponentType&, EntityId& id)
		{
			if (id && prefab.Find(id) == Entity::None && prefab.Find(idOf(id)) != Entity::None)
				id = idOf(id);
		});
}

Result<Json> ApplyChanges(EditContext& edit, const ChooseArguments& arguments)
{
	Result<Choice> choice = Choose(edit, arguments);
	if (!choice)
		return choice.GetError();
	const World& world = edit.Scene();
	const Entity copy = choice->Copy;
	const PrefabLink link = *world.LinkOf(copy);
	std::unique_ptr<World> content = link.Content->Entities->Copy();
	const Entity root = content->ChildrenOf(Entity::None).front();
	ChangeOriginal(*content, root, choice->Taken.Root, choice->Kept.Root);
	for (const auto& [part, changes] : choice->Taken.Parts)
		ChangeOriginal(*content, content->Find(part), changes, choice->Kept.Parts[part]);
	std::erase_if(choice->Kept.Parts, [](const auto& each) { return each.second.IsEmpty(); });
	for (const EntityId part : choice->Taken.Without)
		if (const Entity gone = content->Find(part); gone != Entity::None)
			content->Destroy(gone);
	for (const Entity entity : choice->New)
		AddToPrefab(*content, world, copy, entity);
	if (Uses(*content, link.Prefab))
		return Error{std::format("the prefab {} would contain itself", link.Content->Name)};
	const std::vector<std::string> cleared = ClearForeign(*content);

	// How the copy is different from what the prefab will be. That has to be known before anything changes.
	const Prefab file = SavePrefab(*content);
	const auto now = std::make_shared<PrefabContent>();
	now->Id = link.Prefab;
	now->Name = link.Content->Name;
	now->Root = root;
	now->Entities = std::move(content);
	const PrefabLink after{link.Prefab, link.Key, now, std::move(choice->Kept)};
	const PrefabLink wanted{link.Prefab, link.Key, nullptr, ReadChanges(world, copy, after)};
	for (const Entity entity : choice->New)
		edit.Delete(entity); // They come back with the prefab, as parts.
	const Result<void> changed = edit.ChangeAsset(link.Prefab, Prefab::s_AssetKind,
		[&](const Type&, void* value) -> Result<void>
		{
			*static_cast<Prefab*>(value) = file;
			return {};
		});
	if (!changed)
		return changed.GetError();
	if (const Result<std::vector<Error>> made = edit.SetCopy(copy, wanted); !made)
		return made.GetError();
	return Json::MakeObject({{"Prefab", link.Prefab.ToText()}, {"OnlyInScene", ToList(cleared)}});
}

Result<Json> Unpack(EditContext& edit, const UnpackArguments& arguments)
{
	const Result<Entity> copy = FindWholeCopy(edit, arguments.Entity);
	if (!copy)
		return copy.GetError();
	if (const Result<void> good = CheckContent(edit, *copy, false); !good)
		return good.GetError();
	const World& world = edit.Scene();
	std::vector<std::pair<Entity, PrefabLink>> inner;
	if (!arguments.All)
		for (const Entity entity : world.InOrder(*copy))
			if (std::optional<PrefabLink> link = FindCopy(world, entity) == *copy ? DescribeInner(world, *copy, entity)
																				  : std::optional<PrefabLink>())
				inner.push_back({entity, std::move(*link)});
	if (const Result<std::vector<Error>> made = edit.SetCopy(*copy, {}); !made)
		return made.GetError();
	for (const auto& [entity, link] : inner)
		if (const Result<std::vector<Error>> made = edit.SetCopy(entity, link); !made)
			return made.GetError();
	return Json::MakeObject();
}

} // namespace

void AddPrefabCommands(CommandRegistry& commands, Session& session)
{
	commands.AddEdit<CreateArguments>(
		{"Prefab.Create", "Make prefab",
			"Writes an entity with everything below it into a file of its own, of which there can be any number of "
			"copies, and returns that as Prefab. The entity itself becomes the first copy. OnlyInScene names "
			"components with references to entities outside of it, which a prefab cannot have: they stay with this "
			"copy."},
		Create);
	commands.AddEdit<PlaceArguments>(
		{"Prefab.Place", "Place prefab",
			"Puts a copy of a prefab into the scene and returns its first entity as Entity. It changes when the prefab "
			"does, except for what is changed about the copy itself, which is done as with all entities. Its parts can "
			"be deleted and others put below them, but they cannot be moved to another parent. Scene.Open opens the "
			"prefab itself."},
		[&](EditContext& edit, const PlaceArguments& arguments)
		{ return Place(edit, arguments, session.OpenPrefab()); });
	commands.AddQuery<EntityArguments>(
		{"Prefab.Changes", "What is different about a copy",
			"Which prefab an entity is a copy of, and what is different from it. Kind is Value (of a Field), Added or "
			"Removed (a Component), Name, Deleted (a Part) or New (an entity the scene has put below it). References "
			"to other parts name them by their ids in the prefab. The first entity's name, position and rotation are "
			"always the copy's own and not listed."},
		[&](const EntityArguments& arguments) { return ReadCopy(session.Shown(), arguments); });
	commands.AddEdit<ChooseArguments>(
		{"Prefab.Apply", "Apply to prefab",
			"Puts what is different about a copy into its prefab, and so into all other copies that are not different "
			"in the same. For a whole copy that includes parts that were deleted and entities that were put below it; "
			"one of these alone can be named as Entity too. It goes into the prefab that was placed, also if the part "
			"comes from another one inside of that. The file is written at once. OnlyInScene as for Prefab.Create."},
		ApplyChanges);
	commands.AddEdit<ChooseArguments>(
		{"Prefab.Revert", "Revert to prefab",
			"Makes a copy as its prefab is, in all that is different or a part of that. What the scene has put below "
			"it stays."},
		RevertChanges);
	commands.AddEdit<UnpackArguments>(
		{"Prefab.Unpack", "Unpack prefab",
			"Makes ordinary entities of a copy, which follow no prefab any more. They stay as they are."},
		Unpack);
}

} // namespace Engine::Editor
