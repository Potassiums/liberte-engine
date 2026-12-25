#pragma once
// Prefabs: an entity with everything below it in a file of its own, of which there can be any number of copies. When
// the prefab changes, all copies change with it, except for what is different about them. docs/PREFABS.md tells how it
// works for those who use it.
//
// A copy consists of ordinary entities. Only its first one, its root, has a link that says what it is a copy of; what
// is different is found by comparing. So nobody who changes an entity needs to know whether it belongs to a copy.
//
// Entities of a prefab have ids like all others. One that belongs to a copy has the id from the prefab, with its bits
// flipped by a key that is the copy's own. So it has the same on every computer without being written down, it keeps it
// when the prefab changes, and a copy inside of a prefab that is itself copied comes out the same either way.
#include "Engine/World/PrefabAsset.h"
#include "Engine/World/World.h"

#include <map>
#include <set>

namespace Engine
{

AssetImporter MakePrefabImporter();

// A prefab with its entities, and with those of the prefabs in it. It is shared by all copies and never changed.
struct PrefabContent
{
	AssetId Id;
	std::string Name; // Of the file.
	std::unique_ptr<const World> Entities;
	Entity Root = Entity::None;
	std::vector<Error> Problems; // What could not be read and was kept.
};

// How an entity of a copy is different from its original.
struct EntityChanges
{
	std::string Name;                             // Empty: it has the same.
	std::map<std::string, ComponentData> Changed; // By component: the paths of fields with their values, for SetFields.
	std::map<std::string, ComponentData> Added;   // With all fields.
	std::set<std::string> Removed;

	bool IsEmpty() const { return Name.empty() && Changed.empty() && Added.empty() && Removed.empty(); }
	bool operator==(const EntityChanges&) const = default;
};

// How a copy is different from its prefab. Entities that belong to the copy are named by their ids in the prefab, also
// where a component refers to one, and others by those they have.
struct CopyChanges
{
	// Position and Rotation of the root. They are always the copy's own, as its name is. Null: it has no Transform.
	Json Place;
	EntityChanges Root;
	std::map<EntityId, EntityChanges> Parts; // The entities below it.
	std::set<EntityId> Without;              // Parts that were deleted, each with what was below it.
	// Entities of the scene that lie below a part. Those directly below the root are not in it.
	std::map<EntityId, EntityId> Attached;

	bool operator==(const CopyChanges&) const = default;
};

struct PrefabLink
{
	AssetId Prefab;
	EntityId Key; // As a rule the id of the root.
	// What the entities were made from. Null: the prefab cannot be read, and there is only the root.
	std::shared_ptr<const PrefabContent> Content;
	// The copy's own that comparing does not show: what has no place now, because the prefab does not have it, or not
	// yet again, and what the prefab has come to say as well. It is saved all the same.
	CopyChanges Kept;

	EntityId Flip(EntityId id) const { return {id.Value ^ Key.Value}; } // Of a part, either way.
	bool operator==(const PrefabLink&) const = default;
};

// The root of the copy an entity belongs to. None: it is an ordinary one, though it may lie below a part.
Entity FindCopy(const World& world, Entity entity);
// The same entity in the prefab of that copy, which it has to belong to.
Entity FindOriginal(const World& world, Entity copy, Entity entity);
// The entity of the copy that has this original. None: it was deleted.
Entity FindPart(const World& world, Entity copy, Entity original);
// How many entities directly below it belong to the same copy as it does. They come before all others.
size_t CountPartsBelow(const World& world, Entity entity);

// How the entities at and below `root` differ from what the link says, which need not be its own.
CopyChanges ReadChanges(const World& world, Entity root, const PrefabLink& link);
// The same for one entity that belongs to this copy.
EntityChanges ReadChangesOf(const World& world, Entity copy, Entity entity);
// Whether one path of a field is the other or leads into it: "Keys[1].Value" into "Keys".
bool LeadsInto(std::string_view path, std::string_view other);
// What a part would be a copy of if that around it were none any more: the prefab has a copy of another one there.
// Without Content, as below. Nothing: of nothing.
std::optional<PrefabLink> DescribeInner(const World& world, Entity copy, Entity part);
// Everything that is needed to make this copy again: its link, with all changes as Kept and without the Content.
PrefabLink DescribeCopy(const World& world, Entity copy);

// Makes an entity a copy as `link` describes it, with parts that are there already or are made. What it was a copy of
// before no longer counts, except that parts go which only that one had. Without content it only gets the link and a
// place. Fails if an entity elsewhere has the id of one of the parts. Returns what could not be read, with the names of
// parts but not that of the root.
Result<std::vector<Error>> MakeCopy(
	World& world, Entity root, PrefabLink link, std::shared_ptr<const PrefabContent> content);

// Sets what fits of `changes` in a component and returns the rest. The names of messages begin with `name`.
Json SetWhatFits(
	const Type& type, void* value, const Json& changes, const std::string& name, std::vector<Error>& problems);

// Whether a copy of this prefab is anywhere in it, also inside of others.
bool Uses(const World& world, AssetId prefab);

} // namespace Engine
