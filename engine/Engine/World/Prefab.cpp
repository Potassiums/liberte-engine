#include "Engine/World/Prefab.h"

#include "Engine/Core/File.h"
#include "Engine/Reflect/Value.h"
#include "Engine/World/Transform.h"

#include <algorithm>
#include <array>
#include <format>
#include <unordered_set>

namespace Engine
{

namespace
{

constexpr int s_PrefabFormat = 1;
constexpr const char* s_Transform = "Transform";
// Of the root's Transform.
constexpr std::array<const char*, 2> s_PlaceFields = {"Position", "Rotation"};

} // namespace

// --- files -----------------------------------------------------------------------------------------------------------

void Describe(StructBuilder<Prefab>& type)
{
	type.Name("Prefab").Note("An entity with everything below it, of which scenes have copies");
	type.Field("Versions", &Prefab::Versions, {.Note = "Of the components in it"});
	type.Field("Entities", &Prefab::Entities, {.Note = "As in a scene's file. The first one is above all others"});
}

namespace
{

Result<Prefab> ReadPrefab(const std::filesystem::path& path)
{
	const Result<Json> json = ReadJsonFile(path);
	if (!json)
		return json.GetError();
	const auto wrong = [&](const Json& at, std::string message)
	{ return at.ErrorHere(std::move(message), PathToUtf8(path)); };
	const Json* const kind = json->Find("kind");
	if (!kind || !(*kind == Json(Prefab::s_AssetKind)))
		return wrong(*json, "this is no prefab: \"kind\" has to be \"Prefab\"");
	const Json* const format = json->Find("format");
	if (!format || !format->IsInteger() || format->AsInteger() < 1 || format->AsInteger() > s_PrefabFormat)
		return wrong(
			*json, std::format("\"format\" has to be {}: this program reads no other prefabs", s_PrefabFormat));
	const Json* const versions = json->Find("versions");
	const Json* const entities = json->Find("entities");
	if (!versions || !versions->IsObject() || !entities || !entities->IsArray())
		return wrong(*json, "a prefab has \"versions\", an object, and \"entities\", a list");
	return Prefab{*versions, *entities};
}

class PrefabFile : public AssetFile
{
public:
	explicit PrefabFile(std::filesystem::path path)
		: m_Path(std::move(path))
	{
	}
	Result<std::shared_ptr<const void>> Read(const AssetPart*) override
	{
		Result<Prefab> prefab = ReadPrefab(m_Path);
		if (!prefab)
			return prefab.GetError();
		return std::shared_ptr<const void>(std::make_shared<Prefab>(prefab.Take()));
	}

private:
	std::filesystem::path m_Path;
};

} // namespace

AssetImporter MakePrefabImporter()
{
	return {.Kind = Prefab::s_AssetKind,
		.Extensions = {".prefab"},
		.Open = [](const AssetSource& source) -> Result<std::unique_ptr<AssetFile>>
		{ return std::unique_ptr<AssetFile>(std::make_unique<PrefabFile>(source.Path)); },
		.Content = &TypeOf<Prefab>(),
		.ReadContent = [](const std::filesystem::path& path, void* content) -> Result<void>
		{
			Result<Prefab> prefab = ReadPrefab(path);
			if (!prefab)
				return prefab.GetError();
			*static_cast<Prefab*>(content) = prefab.Take();
			return {};
		},
		.WriteContent =
			[](const std::filesystem::path& path, const void* content)
		{
			const Prefab& prefab = *static_cast<const Prefab*>(content);
			return WriteJsonFile(path, Json::MakeObject({{"format", s_PrefabFormat}, {"kind", Prefab::s_AssetKind},
										   {"versions", prefab.Versions}, {"entities", prefab.Entities}}));
		},
		.StartContent =
			[](std::string_view name, void* content)
		{
			Prefab& prefab = *static_cast<Prefab*>(content);
			prefab.Versions = Json::MakeObject({{s_Transform, TypeOf<Transform>().Version}});
			prefab.Entities = Json::MakeArray({Json::MakeObject({{"id", EntityId::Make().ToText()},
				{"name", std::string(name)}, {"components", Json::MakeObject({{s_Transform, ToJson(Transform())}})}})});
		}};
}

// --- which entity is which -------------------------------------------------------------------------------------------

namespace
{

// Which entity of the prefab has this id in a copy with this root. None: it does not belong to it.
Entity OriginalOf(const PrefabLink& link, EntityId root, EntityId id)
{
	if (!link.Content)
		return Entity::None;
	if (id == root)
		return link.Content->Root;
	const Entity found = link.Content->Entities->Find(link.Flip(id));
	return found == link.Content->Root ? Entity::None : found; // The root has an id of its own.
}

EntityId IdInCopy(const PrefabLink& link, EntityId root, Entity original)
{
	return original == link.Content->Root ? root : link.Flip(link.Content->Entities->IdOf(original));
}

// Turns references to entities of a copy into those to their originals.
void NameOriginals(const PrefabLink& link, EntityId root, const Type& type, void* value)
{
	ForEachEntityId(type, value,
		[&](EntityId& id)
		{
			if (const Entity original = id ? OriginalOf(link, root, id) : Entity::None; original != Entity::None)
				id = link.Content->Entities->IdOf(original);
		});
}

} // namespace

Entity FindCopy(const World& world, Entity entity)
{
	if (world.Links().empty())
		return Entity::None;
	const EntityId id = world.IdOf(entity);
	for (; entity != Entity::None; entity = world.ParentOf(entity))
		if (const PrefabLink* link = world.LinkOf(entity))
			return id == world.IdOf(entity) || OriginalOf(*link, world.IdOf(entity), id) != Entity::None ? entity
																										 : Entity::None;
	return Entity::None;
}

Entity FindOriginal(const World& world, Entity copy, Entity entity)
{
	return OriginalOf(*world.LinkOf(copy), world.IdOf(copy), world.IdOf(entity));
}

Entity FindPart(const World& world, Entity copy, Entity original)
{
	return world.Find(IdInCopy(*world.LinkOf(copy), world.IdOf(copy), original));
}

size_t CountPartsBelow(const World& world, Entity entity)
{
	const Entity copy = entity == Entity::None ? Entity::None : FindCopy(world, entity);
	if (copy == Entity::None)
		return 0;
	return static_cast<size_t>(std::ranges::count_if(
		world.ChildrenOf(entity), [&](Entity child) { return FindOriginal(world, copy, child) != Entity::None; }));
}

// --- what is different -----------------------------------------------------------------------------------------------

namespace
{

// Puts together what comparing shows about a component and what is remembered of it.
void AddTo(
	EntityChanges& changes, const ComponentType& component, const void* before, const void* now, const Json& found)
{
	const Type& type = component.Description;
	const auto known = changes.Changed.find(component.Name);
	// What is remembered of another version could not be brought to this one: it is kept until there is something new.
	if (known == changes.Changed.end() || known->second.Version != type.Version)
	{
		if (!found.AsObject().empty())
			changes.Changed[component.Name] = {type.Version, found};
		return;
	}
	std::vector<Json::Member> fields, shown = found.AsObject();
	for (const Json::Member& kept : known->second.Fields.AsObject())
	{
		const auto isInside = [&](const Json::Member& field) { return LeadsInto(field.Name, kept.Name); };
		const auto isAround = [&](const Json::Member& field)
		{ return field.Name != kept.Name && LeadsInto(kept.Name, field.Name); };
		if (std::ranges::any_of(shown, isAround))
			continue; // All of that is the copy's own now.
		AnyValue value(type, before);
		const Json alone = Json::MakeObject({{kept.Name, kept.Value}});
		if (SetFields(type, value.Data(), alone, component.Name))
		{
			// It is one thing that belongs to the copy, whatever the prefab has in its place.
			value = AnyValue(type, now);
			const Result<ValueRef> at = FindValue(type, value.Data(), kept.Name, component.Name);
			fields.push_back({kept.Name, at ? ToJson(*at->ValueType, at->Value) : Json()}); // Null: it is taken out.
			std::erase_if(shown, isInside);
		}
		else if (std::ranges::none_of(shown, isInside))
			fields.push_back(kept);
	}
	std::ranges::move(shown, std::back_inserter(fields));
	Json all = Json::MakeObject();
	for (Json::Member& field : fields)
		all.Set(field.Name, std::move(field.Value));
	known->second = {type.Version, std::move(all)};
}

ComponentData WithOriginals(
	const World& world, Entity entity, const std::string& name, const PrefabLink& link, EntityId root)
{
	const ComponentType* const type = world.Registry().Find(name);
	const void* const component = type ? world.TryGet(entity, *type) : nullptr;
	if (!component)
		return *world.Read(entity, name);
	AnyValue value(type->Description, component);
	NameOriginals(link, root, type->Description, value.Data());
	return {type->Description.Version, ToJson(type->Description, value.Data())};
}

void CompareComponents(
	const World& world, Entity entity, Entity original, const PrefabLink& link, EntityId root, EntityChanges& changes)
{
	const World& prefab = *link.Content->Entities;
	const bool isRoot = original == link.Content->Root;
	for (const ComponentType* type : world.Registry().All())
	{
		const void* const before = prefab.TryGet(original, *type);
		const void* const now = world.TryGet(entity, *type);
		if (!before || !now || changes.Added.contains(type->Name))
			continue;
		std::optional<AnyValue> named;
		if (CanNameEntities(type->Description))
		{
			named.emplace(type->Description, now);
			NameOriginals(link, root, type->Description, named->Data());
		}
		const void* const after = named ? named->Data() : now;
		const bool isSame = AreEqual(type->Description, before, after);
		if (isSame && !changes.Changed.contains(type->Name))
			continue;
		Json fields = isSame ? Json::MakeObject() : FindChanges(type->Description, before, after);
		if (isRoot && type->Name == s_Transform)
			for (const char* const name : s_PlaceFields)
				fields.Remove(name);
		AddTo(changes, *type, before, after, fields);
	}
	// Those that only one of the two has, or has as something that cannot be read.
	const auto isRead = [&](const World& in, Entity at, const std::string& name)
	{
		const ComponentType* const type = in.Registry().Find(name);
		return type && in.TryGet(at, *type);
	};
	const std::vector<std::string> names = world.ComponentsOf(entity);
	std::erase_if(changes.Added, [&](const auto& added) { return !std::ranges::binary_search(names, added.first); });
	for (const std::string& name : names)
	{
		const bool isOwn = changes.Added.contains(name);
		if (!isOwn && isRead(prefab, original, name) && isRead(world, entity, name))
			continue;
		ComponentData now = WithOriginals(world, entity, name, link, root);
		if (!isOwn && prefab.Read(original, name) == now)
			continue;
		changes.Added[name] = std::move(now);
		changes.Removed.erase(name);
		changes.Changed.erase(name);
	}
	for (const std::string& name : prefab.ComponentsOf(original))
		if (!std::ranges::binary_search(names, name))
		{
			changes.Removed.insert(name);
			changes.Changed.erase(name);
		}
}

void CompareEntity(
	const World& world, Entity entity, Entity original, const PrefabLink& link, EntityId root, EntityChanges& changes)
{
	const std::string& name = link.Content->Entities->NameOf(original);
	if (original != link.Content->Root && world.NameOf(entity) != name)
		changes.Name = world.NameOf(entity);
	CompareComponents(world, entity, original, link, root, changes);
}

Json PlaceOf(const World& world, Entity root)
{
	const Transform* const transform = world.TryGet<Transform>(root);
	if (!transform)
		return {};
	const Json fields = ToJson(*transform);
	Json place = Json::MakeObject();
	for (const char* const name : s_PlaceFields)
		place.Set(name, *fields.Find(name));
	return place;
}

} // namespace

bool LeadsInto(std::string_view path, std::string_view other)
{
	return path.starts_with(other) &&
		   (path.size() == other.size() || path[other.size()] == '[' || path[other.size()] == '.');
}

CopyChanges ReadChanges(const World& world, Entity root, const PrefabLink& link)
{
	CopyChanges out = link.Kept;
	const EntityId rootId = world.IdOf(root);
	if (Json place = PlaceOf(world, root); !place.IsNull())
		out.Place = std::move(place);
	else if (link.Content)
		out.Place = {};
	// What could not be put where it belongs lies below the root, unless somebody has moved it since.
	std::erase_if(out.Attached,
		[&](const auto& attached)
		{
			const Entity entity = world.Find(attached.first);
			return entity == Entity::None || world.ParentOf(entity) != root;
		});
	if (!link.Content)
	{
		// Nobody knows what the prefab has, so all that somebody gave its place holder is new.
		for (const std::string& name : world.ComponentsOf(root))
			if (name != s_Transform)
				out.Root.Added[name] = *world.Read(root, name);
		return out;
	}

	const World& prefab = *link.Content->Entities;
	std::unordered_set<Entity> gone;
	for (const Entity original : prefab.InOrder(link.Content->Root))
	{
		if (gone.contains(prefab.ParentOf(original)))
		{
			gone.insert(original);
			continue;
		}
		const EntityId id = prefab.IdOf(original);
		const Entity entity = world.Find(IdInCopy(link, rootId, original));
		if (entity == Entity::None)
		{
			gone.insert(original);
			out.Without.insert(id);
			continue;
		}
		out.Without.erase(id);
		const bool isRoot = original == link.Content->Root;
		EntityChanges changes = isRoot ? std::move(out.Root) : std::exchange(out.Parts[id], {});
		CompareEntity(world, entity, original, link, rootId, changes);
		if (isRoot)
			out.Root = std::move(changes);
		else if (changes.IsEmpty())
			out.Parts.erase(id);
		else
			out.Parts[id] = std::move(changes);
		if (!isRoot)
			for (const Entity child : world.ChildrenOf(entity))
				if (OriginalOf(link, rootId, world.IdOf(child)) == Entity::None)
					out.Attached[world.IdOf(child)] = id;
	}
	return out;
}

EntityChanges ReadChangesOf(const World& world, Entity copy, Entity entity)
{
	const PrefabLink& link = *world.LinkOf(copy);
	const EntityId root = world.IdOf(copy);
	const Entity original = OriginalOf(link, root, world.IdOf(entity));
	if (original == Entity::None)
		return entity == copy ? ReadChanges(world, copy, link).Root : EntityChanges();
	EntityChanges changes;
	if (entity == copy)
		changes = link.Kept.Root;
	else if (const auto kept = link.Kept.Parts.find(link.Content->Entities->IdOf(original));
		kept != link.Kept.Parts.end())
		changes = kept->second;
	CompareEntity(world, entity, original, link, root, changes);
	return changes;
}

std::optional<PrefabLink> DescribeInner(const World& world, Entity copy, Entity part)
{
	const PrefabLink& outer = *world.LinkOf(copy);
	const Entity original = OriginalOf(outer, world.IdOf(copy), world.IdOf(part));
	const PrefabLink* const inner = original == Entity::None ? nullptr : outer.Content->Entities->LinkOf(original);
	if (!inner)
		return {};
	const PrefabLink alone{inner->Prefab, outer.Flip(inner->Key), inner->Content, {}};
	return PrefabLink{alone.Prefab, alone.Key, nullptr, ReadChanges(world, part, alone)};
}

PrefabLink DescribeCopy(const World& world, Entity copy)
{
	const PrefabLink& link = *world.LinkOf(copy);
	return {link.Prefab, link.Key, nullptr, ReadChanges(world, copy, link)};
}

// --- making copies ---------------------------------------------------------------------------------------------------

Json SetWhatFits(
	const Type& type, void* value, const Json& changes, const std::string& name, std::vector<Error>& problems)
{
	if (SetFields(type, value, changes, name)) // As a rule all of them fit, and some only together.
		return Json::MakeObject();
	Json rest = Json::MakeObject();
	for (const Json::Member& change : changes.AsObject())
		if (const Result<void> good = SetFields(type, value, Json::MakeObject({{change.Name, change.Value}}), name);
			!good)
		{
			rest.Set(change.Name, change.Value);
			problems.push_back(good.GetError());
		}
	return rest;
}

namespace
{

class CopyMaker
{
public:
	CopyMaker(World& world, Entity root, PrefabLink link, std::shared_ptr<const PrefabContent> content)
		: m_World(world),
		  m_Root(root),
		  m_RootId(world.IdOf(root)),
		  m_Wanted(std::exchange(link.Kept, {})),
		  m_Link(std::move(link))
	{
		m_Link.Content = std::move(content);
	}

	Result<std::vector<Error>> Run()
	{
		if (!m_Link.Content)
		{
			LeavePlaceHolder();
			PutPlace(true);
			m_Link.Kept = std::move(m_Wanted);
			m_World.SetLink(m_Root, std::make_shared<PrefabLink>(std::move(m_Link)));
			return std::vector<Error>();
		}
		if (const Result<void> good = FindOriginals(); !good)
			return good.GetError();
		FindGone();
		PutEntities();
		for (const auto& [original, entity] : m_Entities)
			PutComponents(original, entity);
		PutPlace(false);
		DestroyGone();
		PutAttached();
		m_Link.Kept.Place = {};
		for (auto& [id, changes] : m_Wanted.Parts) // Those that are not there.
			m_Link.Kept.Parts[id] = std::move(changes);
		m_World.SetLink(m_Root, std::make_shared<PrefabLink>(std::move(m_Link)));
		return std::move(m_Problems);
	}

private:
	const World& Original() const { return *m_Link.Content->Entities; }

	Result<void> FindOriginals()
	{
		std::unordered_set<Entity> without;
		for (const EntityId id : m_Wanted.Without)
			if (const Entity original = Original().Find(id);
				original != Entity::None && original != m_Link.Content->Root)
				without.insert(original);
			else
				m_Link.Kept.Without.insert(id);
		for (const Entity original : Original().InOrder(m_Link.Content->Root))
		{
			if (without.contains(Original().ParentOf(original)))
			{
				// It goes with the one above it. Should it get another place, it is still one that was deleted.
				if (!without.insert(original).second)
					m_Link.Kept.Without.insert(Original().IdOf(original));
				continue;
			}
			if (without.contains(original))
				continue;
			const EntityId id = IdInCopy(m_Link, m_RootId, original);
			const Entity there = m_World.Find(id);
			if (there != Entity::None && !m_World.IsInside(there, m_Root))
				return Error{std::format("\"{}\" of the prefab {} has the id {} in this copy, which \"{}\" has already",
					Original().NameOf(original), m_Link.Content->Name, id.ToText(), m_World.NameOf(there))};
			m_Originals.push_back(original);
			m_Ids.insert(id);
		}
		return {};
	}

	// Nobody can say any more what the prefab has. It is in `m_Wanted`, whatever was different.
	void LeavePlaceHolder()
	{
		const PrefabLink* const before = m_World.LinkOf(m_Root);
		if (!before || !before->Content)
			return;
		m_Ids.insert(m_RootId); // It stays.
		FindGone();
		DestroyGone();
		for (const std::string& name : m_World.ComponentsOf(m_Root))
			if (name != s_Transform)
				m_World.Remove(m_Root, std::string_view(name));
	}

	// Parts that it had as a copy until now and will not have any more.
	void FindGone()
	{
		const PrefabLink* const before = m_World.LinkOf(m_Root);
		if (!before || !before->Content)
			return;
		const World& old = *before->Content->Entities;
		for (const Entity original : old.InOrder(before->Content->Root))
		{
			const EntityId id = IdInCopy(*before, m_RootId, original);
			if (const Entity entity = m_World.Find(id); entity != Entity::None && !m_Ids.contains(id))
				m_Gone.push_back(entity);
		}
	}

	void PutEntities()
	{
		std::unordered_map<Entity, Entity> byOriginal;
		std::unordered_map<Entity, size_t> counts; // How many parts are in their place below an entity.
		for (const Entity original : m_Originals)
		{
			Entity entity = m_Root;
			if (original != m_Link.Content->Root)
			{
				const auto changes = m_Wanted.Parts.find(Original().IdOf(original));
				const bool isRenamed = changes != m_Wanted.Parts.end() && !changes->second.Name.empty();
				const std::string& name = isRenamed ? changes->second.Name : Original().NameOf(original);
				const Entity parent = byOriginal.at(Original().ParentOf(original));
				const size_t index = counts[parent]++;
				const EntityId id = IdInCopy(m_Link, m_RootId, original);
				entity = m_World.Find(id);
				if (entity == Entity::None)
					entity = m_World.Create(name, parent, index, id);
				else
				{
					m_World.SetName(entity, name);
					const std::vector<Entity>& siblings = m_World.ChildrenOf(parent);
					if (index >= siblings.size() || siblings[index] != entity)
						m_World.SetParent(entity, parent, index);
				}
			}
			byOriginal[original] = entity;
			m_Entities.push_back({original, entity});
		}
	}

	void PutComponents(Entity original, Entity entity)
	{
		const bool isRoot = entity == m_Root;
		const EntityId id = Original().IdOf(original);
		EntityChanges wanted;
		if (isRoot)
			wanted = std::exchange(m_Wanted.Root, {});
		else if (const auto found = m_Wanted.Parts.find(id); found != m_Wanted.Parts.end())
		{
			wanted = std::move(found->second);
			m_Wanted.Parts.erase(found);
		}
		if (wanted.Name != Original().NameOf(original))
			wanted.Name.clear(); // It has it, and that shows.
		m_Name = isRoot ? "" : m_World.NameOf(entity) + ": ";
		for (const ComponentType* type : m_World.Registry().All())
		{
			const std::optional<AnyValue> value = MakeComponent(*type, original, wanted);
			void* const now = m_World.TryGet(entity, *type);
			if (!value && now)
				m_World.Remove(entity, *type);
			if (!value || (now && AreEqual(type->Description, now, value->Data())))
				continue;
			AnyValue copy(type->Description, value->Data());
			type->Description.MoveAssign(now ? now : m_World.Add(entity, *type), copy.Data());
		}
		PutUnread(original, entity, wanted);
		if (wanted.IsEmpty())
			return;
		if (isRoot)
			m_Link.Kept.Root = std::move(wanted);
		else
			m_Link.Kept.Parts[id] = std::move(wanted);
	}

	// Takes out of `wanted` what it has done and what can be seen by comparing.
	std::optional<AnyValue> MakeComponent(const ComponentType& type, Entity original, EntityChanges& wanted)
	{
		const Type& description = type.Description;
		if (const auto added = wanted.Added.find(type.Name); added != wanted.Added.end())
		{
			AnyValue value(description);
			const ComponentData& data = added->second;
			if (!FromVersionedJson(description, value.Data(), data.Version, data.Fields, type.Name))
				return {}; // PutUnread says why.
			NameParts(description, value.Data(), nullptr);
			if (!Original().Read(original, type.Name))
				wanted.Added.erase(added);
			return value;
		}
		const void* const before = Original().TryGet(original, type);
		if (!before || wanted.Removed.contains(type.Name))
			return {};
		AnyValue value(description, before);
		if (const auto changed = wanted.Changed.find(type.Name); changed != wanted.Changed.end())
		{
			ComponentData& data = changed->second;
			const Result<Json> fields = UpgradeChanges(description, data.Version, data.Fields, type.Name);
			if (!fields)
				Tell(fields.GetError());
			else
			{
				std::vector<Error> problems;
				const Json rest = SetWhatFits(description, value.Data(), *fields, type.Name, problems);
				for (Error& problem : problems)
					Tell(std::move(problem));
				// What the prefab says as well does not show that it is the copy's own. That has to be remembered: the
				// prefab may think better of it, if only because somebody undoes what they did to it.
				AnyValue named(description, value.Data());
				NameParts(description, named.Data(), before); // By now a part may be what was an entity of the scene.
				NameOriginals(m_Link, m_RootId, description, named.Data());
				const Json shown = FindChanges(description, before, named.Data());
				data = {description.Version, Json::MakeObject()};
				for (const Json::Member& field : fields->AsObject())
					if (rest.Find(field.Name) || !shown.Find(field.Name))
						data.Fields.Set(field.Name, field.Value);
				if (data.Fields.AsObject().empty())
					wanted.Changed.erase(changed);
			}
		}
		NameParts(description, value.Data(), before);
		return value;
	}

	// References to originals become those to the parts of this copy. One of the copy's own to a part that goes keeps
	// the id which that had, and has again if it comes back. `inPrefab`: what the prefab has in place of the value.
	void NameParts(const Type& type, void* value, const void* inPrefab) const
	{
		const auto isOwn = [&](EntityId id)
		{
			bool isFound = false;
			if (inPrefab)
				ForEachEntityId(type, AnyValue(type, inPrefab).Data(),
					[&](const EntityId& each) { isFound = isFound || each == id; });
			return !isFound;
		};
		const PrefabLink* before = m_World.LinkOf(m_Root);
		if (before && (!before->Content || before->Prefab != m_Link.Prefab || before->Key != m_Link.Key))
			before = nullptr;
		ForEachEntityId(type, value,
			[&](EntityId& id)
			{
				for (const PrefabLink* const link : {&m_Link, before})
					if (const Entity original = id && link ? link->Content->Entities->Find(id) : Entity::None;
						original != Entity::None && (link != before || isOwn(id)))
					{
						id = IdInCopy(*link, m_RootId, original);
						return;
					}
			});
	}

	// Components that nobody understands, because their plugin is missing, say.
	void PutUnread(Entity original, Entity entity, EntityChanges& wanted)
	{
		std::map<std::string, ComponentData> all;
		for (const KeptComponent& kept : Original().KeptOf(original))
			if (!wanted.Removed.contains(kept.Name))
				all[kept.Name] = kept.Data;
		const auto isInPrefab = [&](const std::string& name) { return Original().Read(original, name).has_value(); };
		for (const auto& [name, data] : wanted.Added)
			if (const ComponentType* type = m_World.Registry().Find(name); !type || !m_World.TryGet(entity, *type))
				all[name] = data;
		std::erase_if(wanted.Added, [&](const auto& added) { return !isInPrefab(added.first); });
		std::vector<std::string> before;
		for (const KeptComponent& kept : m_World.KeptOf(entity))
			before.push_back(kept.Name);
		for (const std::string& name : before)
			if (!all.contains(name))
				m_World.Remove(entity, std::string_view(name));
		for (const auto& [name, data] : all)
			if (m_World.Read(entity, name) != data)
				if (const Result<void> good = m_World.Write(entity, name, data); !good)
					Tell(good.GetError());
		// What the prefab has no more is not removed from it either, but might be again.
		std::erase_if(wanted.Removed, isInPrefab);
	}

	// The copy's own, whatever the prefab has. `always`: also if it has no Transform.
	void PutPlace(bool always)
	{
		if (!m_Wanted.Place.IsObject())
			return;
		Transform* transform = m_World.TryGet<Transform>(m_Root);
		if (!transform && always)
			transform = &m_World.Add<Transform>(m_Root);
		if (!transform)
			return;
		m_Name.clear();
		if (const Result<void> good = SetFields(TypeOf<Transform>(), transform, m_Wanted.Place, s_Transform); !good)
			Tell(good.GetError());
	}

	void DestroyGone()
	{
		const std::unordered_set<Entity> gone(m_Gone.begin(), m_Gone.end());
		// What the scene has put below them stays, and is remembered as having been there.
		for (const Entity entity : m_Gone)
			for (const Entity child : std::vector(m_World.ChildrenOf(entity)))
				if (!gone.contains(child))
					m_World.SetParent(child, m_Root);
		for (auto entity = m_Gone.rbegin(); entity != m_Gone.rend(); ++entity)
			m_World.Destroy(*entity);
	}

	void PutAttached()
	{
		std::vector<std::pair<Entity, EntityId>> all;
		for (const auto& [child, part] : m_Wanted.Attached)
			if (const Entity entity = m_World.Find(child);
				entity != Entity::None && !m_Ids.contains(child) && m_World.IsInside(entity, m_Root))
				all.push_back({entity, part});
		if (all.size() > 1) // They keep the order they have.
		{
			std::unordered_map<Entity, size_t> places;
			for (const Entity entity : m_World.InOrder(m_Root))
				places.insert({entity, places.size()});
			std::ranges::sort(all, {}, [&](const auto& each) { return places.at(each.first); });
		}
		for (const auto& [entity, part] : all)
		{
			const Entity original = Original().Find(part);
			const Entity parent =
				original == Entity::None ? Entity::None : m_World.Find(IdInCopy(m_Link, m_RootId, original));
			if (parent == Entity::None || m_World.IsInside(parent, entity))
				m_Link.Kept.Attached[m_World.IdOf(entity)] = part;
			else if (m_World.ParentOf(entity) != parent)
				m_World.SetParent(entity, parent);
		}
	}

	void Tell(Error problem)
	{
		problem.Message = m_Name + problem.Message;
		m_Problems.push_back(std::move(problem));
	}

	World& m_World;
	Entity m_Root;
	EntityId m_RootId;
	CopyChanges m_Wanted; // What is still to be done of it.
	PrefabLink m_Link;    // What it will have.
	std::vector<Entity> m_Originals;
	std::unordered_set<EntityId> m_Ids; // Of the parts.
	std::vector<Entity> m_Gone;         // Parents first.
	std::vector<std::pair<Entity, Entity>> m_Entities;
	std::string m_Name; // Of the part that messages are about, and a colon.
	std::vector<Error> m_Problems;
};

} // namespace

Result<std::vector<Error>> MakeCopy(
	World& world, Entity root, PrefabLink link, std::shared_ptr<const PrefabContent> content)
{
	return CopyMaker(world, root, std::move(link), std::move(content)).Run();
}

bool Uses(const World& world, AssetId prefab)
{
	return std::ranges::any_of(world.Links(),
		[&](const auto& entry)
		{
			const PrefabLink& link = *entry.second;
			return link.Prefab == prefab || (link.Content && Uses(*link.Content->Entities, prefab));
		});
}

} // namespace Engine
