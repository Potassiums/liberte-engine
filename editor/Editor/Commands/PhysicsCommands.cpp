#include "Editor/Commands/PhysicsCommands.h"

#include "Editor/Commands/Answers.h"
#include "Editor/Session.h"
#include "Engine/Math/Outline.h"
#include "Engine/Physics/JointShape.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Physics/SolidShape.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <unordered_set>

namespace Engine::Editor
{

namespace
{

constexpr size_t s_FittedPoints = 8; // Of a Polygon. More cost time in every step and are hardly seen.

struct LookFor
{
	std::vector<std::string> Layers;
	bool SeesTriggers = false;
	EntityId Except;
};
template <class T>
void DescribeFilter(StructBuilder<T>& type)
{
	type.Field("Layers", static_cast<std::vector<std::string> T::*>(&LookFor::Layers),
		{.Note = "Only colliders in one of these CollisionLayers of the project. Empty: all"});
	type.Field("SeesTriggers", static_cast<bool T::*>(&LookFor::SeesTriggers));
	type.Field("Except", static_cast<EntityId T::*>(&LookFor::Except),
		{.Note = "An entity that is not looked for, with all that belongs to its body"});
}

struct RayArguments : LookFor
{
	vec3 From{0.0f};
	vec3 To{0.0f};
};
void Describe(StructBuilder<RayArguments>& type)
{
	type.Name("RayArguments");
	type.Field("From", &RayArguments::From, {.Unit = "m", .IsRequired = true});
	type.Field("To", &RayArguments::To, {.Unit = "m", .IsRequired = true});
	DescribeFilter(type);
}

struct OverlapArguments : LookFor
{
	vec3 At{0.0f};
	vec3 Size{1.0f};
};
void Describe(StructBuilder<OverlapArguments>& type)
{
	type.Name("OverlapArguments");
	type.Field("At", &OverlapArguments::At, {.Note = "The middle of the box", .Unit = "m", .IsRequired = true});
	type.Field("Size", &OverlapArguments::Size,
		{.Note = "Of the box, from side to side. A flat scene does not ask for Z", .Unit = "m", .Min = 0.001});
	DescribeFilter(type);
}

struct ReadArguments
{
	EntityId Entity;
};
void Describe(StructBuilder<ReadArguments>& type)
{
	type.Name("PhysicsReadArguments");
	type.Field("Entity", &ReadArguments::Entity,
		{.Note = "One with a Body, a Character or a Collider. Null: only how many of them there are"});
}

enum class FitShape : uint8_t
{
	Automatic,
	Box,
	Sphere,
	Capsule,
	Polygon,
	Convex,
	Mesh,
};
void Describe(EnumBuilder<FitShape>& type)
{
	type.Name("FitShape");
	type.Value("Automatic", FitShape::Automatic,
		"The shape of the Collider that is there already. Without one Tiles for a TileMap, a Capsule for a Character "
		"and a Box for everything else");
	type.Value("Box", FitShape::Box).Value("Sphere", FitShape::Sphere).Value("Capsule", FitShape::Capsule);
	type.Value("Polygon", FitShape::Polygon, "Around what is not empty in a sprite's picture, with up to 8 corners");
	type.Value("Convex", FitShape::Convex,
		"The hull around its meshes, without their dents and holes: for things that fall and are neither a box nor "
		"round. Costs more than a Box, Sphere or Capsule, so take one of those where it is near enough");
	type.Value("Mesh", FitShape::Mesh,
		"The triangles of its meshes as they are: for what stays where it is, such as rooms, landscapes and whole "
		"levels. Cannot fall");
}

struct FitArguments
{
	std::vector<EntityId> Entities;
	FitShape Shape = FitShape::Automatic;
	bool EachPart = false;
};
void Describe(StructBuilder<FitArguments>& type)
{
	type.Name("FitArguments");
	type.Field("Entities", &FitArguments::Entities, {.IsRequired = true});
	type.Field("Shape", &FitArguments::Shape);
	type.Field("EachPart", &FitArguments::EachPart,
		{.Note =
				"True: instead of one Collider for the whole each entity below that shows something gets its own. So a "
				"table keeps the room between its legs, also when one Body above all of them lets it fall"});
}

// ---------------------------------------------------------------------------------------------------------------------

// The bodies of the game that is played or, without one, those a game would begin with.
class Asked
{
public:
	explicit Asked(Session& session)
		: m_Session(session)
	{
		if (session.Game())
			return;
		m_Copy = session.Scene().Copy(); // What makes bodies may write to the world.
		m_Made = std::make_unique<PhysicsWorld>(*m_Copy, session.Assets(), Layers());
		session.Assets().CloseFiles();
	}
	const World& Content() const { return m_Copy ? *m_Copy : m_Session.Game()->Content(); }
	const PhysicsWorld& Physics() const { return m_Made ? *m_Made : m_Session.Game()->Physics(); }

	Result<PhysicsFilter> FilterOf(const LookFor& wanted) const
	{
		PhysicsFilter filter{wanted.Layers, wanted.SeesTriggers, Entity::None};
		for (const std::string& name : wanted.Layers)
			if (std::ranges::find(Layers(), name, &CollisionLayer::Name) == Layers().end())
			{
				std::string names;
				for (const CollisionLayer& layer : Layers())
					names += (names.empty() ? "" : ", ") + layer.Name;
				return Error{std::format(
					"the project has no CollisionLayer named \"{}\". It has {}", name, names.empty() ? "none" : names)};
			}
		if (!wanted.Except)
			return filter;
		filter.Except = Content().Find(wanted.Except);
		if (filter.Except == Entity::None)
			return Error{std::format("there is no entity with the id {}", wanted.Except.ToText())};
		return filter;
	}
	Json Name(Entity entity) const
	{
		if (!Content().IsAlive(entity))
			return Json::MakeObject({{"Entity", Json()}}); // It is gone, and that is why they do not touch any more.
		return Json::MakeObject({{"Entity", Content().IdOf(entity).ToText()}, {"Name", Content().NameOf(entity)}});
	}

private:
	const std::vector<CollisionLayer>& Layers() const
	{
		static const std::vector<CollisionLayer> s_None;
		return m_Session.Project() ? m_Session.Project()->CollisionLayers : s_None;
	}

	Session& m_Session;
	std::unique_ptr<World> m_Copy;
	std::unique_ptr<PhysicsWorld> m_Made;
};

Result<Json> CastRay(Session& session, const RayArguments& arguments)
{
	if (arguments.From == arguments.To)
		return Error{"From and To are the same place, so there is no way between them"};
	const Asked asked(session);
	const Result<PhysicsFilter> filter = asked.FilterOf(arguments);
	if (!filter)
		return filter.GetError();
	const vec3 way = arguments.To - arguments.From;
	const std::optional<PhysicsHit> hit = asked.Physics().CastRay(arguments.From, way, glm::length(way), *filter);
	if (!hit)
		return Json::MakeObject({{"Entity", Json()}});
	Json out = asked.Name(hit->Thing);
	if (hit->Part != hit->Thing)
		out.Set("Collider", asked.Content().IdOf(hit->Part).ToText());
	out.Set("Position", ToJson(hit->Position));
	out.Set("Normal", ToJson(hit->Normal));
	out.Set("Distance", hit->Distance);
	return out;
}

Result<Json> FindInBox(Session& session, const OverlapArguments& arguments)
{
	const Asked asked(session);
	const Result<PhysicsFilter> filter = asked.FilterOf(arguments);
	if (!filter)
		return filter.GetError();
	Json entities = Json::MakeArray();
	const Collider box{.Shape = ColliderShape::Box, .Size = arguments.Size};
	for (const Entity entity : asked.Physics().Overlap(box, arguments.At, quat(1, 0, 0, 0), *filter))
		entities.Append(asked.Name(entity));
	return Json::MakeObject({{"Entities", std::move(entities)}});
}

const char* NameOf(TouchPhase phase)
{
	return phase == TouchPhase::Begins ? "Begins" : phase == TouchPhase::Stays ? "Stays" : "Ends";
}

Result<Json> ReadPhysics(Session& session, const ReadArguments& arguments)
{
	const Asked asked(session);
	const World& world = asked.Content();
	if (!arguments.Entity)
	{
		const PhysicsCounts counts = asked.Physics().Counts();
		Json breaks = Json::MakeArray();
		for (const JointBreak& broken : asked.Physics().Breaks())
		{
			Json one = asked.Name(broken.Joint);
			one.Set("Position", ToJson(broken.Position));
			one.Set("Force", broken.Force);
			one.Set("Torque", broken.Torque);
			breaks.Append(std::move(one));
		}
		return Json::MakeObject({{"Things", counts.Things}, {"Awake", counts.Awake}, {"Touches", counts.Touches},
			{"Joints", counts.Joints}, {"Breaks", std::move(breaks)}});
	}
	const Entity entity = world.Find(arguments.Entity);
	if (entity == Entity::None)
		return Error{std::format("there is no entity with the id {}", arguments.Entity.ToText())};
	const Body* body = world.TryGet<Body>(entity);
	const Character* character = world.TryGet<Character>(entity);
	const Joint* joint = world.TryGet<Joint>(entity);
	if (!body && !character && !joint && !world.Has<Collider>(entity))
		return Error{std::format("\"{}\" has no Body, no Character, no Collider and no Joint", world.NameOf(entity))};
	Json out = Json::MakeObject();
	if (character)
	{
		out.Set("Velocity", ToJson(character->Velocity));
		out.Set("IsOnGround", character->IsOnGround);
		out.Set("IsAtWall", character->IsAtWall);
		out.Set("IsAtCeiling", character->IsAtCeiling);
		const Entity ground = world.Find(character->Ground);
		out.Set("Ground", ground == Entity::None ? Json() : asked.Name(ground));
		out.Set("GroundNormal", ToJson(character->GroundNormal));
		out.Set("GroundVelocity", ToJson(character->GroundVelocity));
	}
	else if (body)
	{
		out.Set("Velocity", ToJson(body->Velocity));
		out.Set("AngularVelocity", ToJson(body->AngularVelocity));
		out.Set("IsAsleep", body->IsAsleep);
	}
	if (joint)
	{
		Json held = Json::MakeObject({{"IsBroken", joint->IsBroken}, {"Travel", joint->Travel}, {"Force", joint->Force},
			{"Torque", joint->Torque}});
		if (const Result<JointEnds> ends = FindEnds(world, entity, *joint); !ends)
			held.Set("Problem", ends.GetError().Message);
		else
		{
			held.Set("Holds", asked.Name(ends->Own));
			held.Set("To", ends->Other == Entity::None ? Json("the world") : asked.Name(ends->Other));
		}
		out.Set("Joint", std::move(held));
	}
	Json touches = Json::MakeArray();
	asked.Physics().EachTouch(entity,
		[&](const Touch& touch)
		{
			Json one = asked.Name(touch.Other);
			one.Set("Phase", NameOf(touch.Phase));
			one.Set("IsTrigger", touch.IsTrigger);
			one.Set("Position", ToJson(touch.Position));
			one.Set("Normal", ToJson(touch.Normal));
			if (touch.Phase == TouchPhase::Begins)
				one.Set("Speed", touch.Speed);
			touches.Append(std::move(one));
		});
	out.Set("Touches", std::move(touches));
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------

// What an entity shows, together with all below it that is not solid in a way of its own. Seen from the entity.
struct Extent
{
	Bounds Box;
	std::vector<vec2> Edges; // Of its sprites.
	bool HasMesh = false;
};

// It, and all below it that is not solid in a way of its own. Parents come first.
std::vector<Entity> OwnOf(const World& world, Entity entity)
{
	std::vector<Entity> out{entity};
	for (size_t i = 0; i < out.size(); i++)
		for (const Entity below : world.ChildrenOf(out[i]))
			if (!world.Has<Collider>(below) && !world.Has<Body>(below) && !world.Has<Character>(below))
				out.push_back(below);
	return out;
}

Result<Extent> ExtentOf(
	Session& session, const World& world, const RenderScene& scene, Entity entity, const std::vector<Entity>& parts)
{
	const mat4 toWorld = WorldMatrix(world, entity, session.Animations());
	if (std::abs(glm::determinant(glm::mat3(toWorld))) < 1e-12f)
		return Error{std::format("\"{}\" is scaled to nothing", world.NameOf(entity))};
	const mat4 toEntity = glm::inverse(toWorld);
	const std::unordered_set<Entity> own(parts.begin(), parts.end());

	Extent extent;
	SceneShapes& shapes = session.Shapes();
	for (const RenderThing& thing : scene.Things)
		if (own.contains(thing.Source))
			if (const Bounds box = shapes.BoundsOf(scene, thing, toEntity); !box.IsEmpty())
			{
				extent.Box.Add(box);
				extent.HasMesh = true;
			}
	for (const RenderFlat& flat : scene.Flats)
	{
		if (!own.contains(flat.Source))
			continue;
		if (flat.Sprite)
			for (const vec3& edge : shapes.EdgesOf(flat))
			{
				const vec3 at(toEntity * vec4(edge, 1));
				extent.Box.Add(at);
				extent.Edges.emplace_back(at);
			}
		else if (!flat.Map->IsEmpty())
		{
			RenderFlat moved = flat;
			moved.WorldFromLocal = toEntity * flat.WorldFromLocal;
			extent.Box.Add(shapes.BoundsOf(moved));
		}
	}
	if (extent.Box.IsEmpty())
		return Error{std::format("\"{}\" shows nothing that a Collider could be fitted to. Component.Set gives it any "
								 "size",
			world.NameOf(entity))};
	return extent;
}

ColliderShape ShapeFor(const World& world, Entity entity, const Collider* before, FitShape wanted)
{
	switch (wanted)
	{
	case FitShape::Box:
		return ColliderShape::Box;
	case FitShape::Sphere:
		return ColliderShape::Sphere;
	case FitShape::Capsule:
		return ColliderShape::Capsule;
	case FitShape::Polygon:
		return ColliderShape::Polygon;
	case FitShape::Convex:
		return ColliderShape::Convex;
	case FitShape::Mesh:
		return ColliderShape::Mesh;
	case FitShape::Automatic:
		break;
	}
	const bool hasTiles = world.Has<TileMap>(entity);
	if (before && (before->Shape != ColliderShape::Tiles || hasTiles))
		return before->Shape;
	return hasTiles ? ColliderShape::Tiles : world.Has<Character>(entity) ? ColliderShape::Capsule : ColliderShape::Box;
}

// To a hundredth of a millimetre: what is calculated would stand in the file as 0.9999999 otherwise.
float Rounded(float metres)
{
	return std::round(metres * 1e5f) / 1e5f + 0.0f;
}

void RoundAll(Collider& collider)
{
	for (int axis = 0; axis < 3; axis++)
	{
		collider.Center[axis] = Rounded(collider.Center[axis]);
		collider.Size[axis] = Rounded(collider.Size[axis]);
	}
	collider.Radius = Rounded(collider.Radius);
	collider.Height = Rounded(collider.Height);
	for (vec2& point : collider.Points)
		point = {Rounded(point.x), Rounded(point.y)};
}

Result<Collider> Fit(Session& session, const World& world, const RenderScene& scene, Entity entity,
	const std::vector<Entity>& parts, FitShape wanted)
{
	const Collider* before = world.TryGet<Collider>(entity);
	Collider collider = before ? *before : Collider();
	collider.Shape = ShapeFor(world, entity, before, wanted);
	if (collider.Shape == ColliderShape::Tiles || IsOfMeshes(collider.Shape))
		return collider; // They are as large as they are.
	const Result<Extent> extent = ExtentOf(session, world, scene, entity, parts);
	if (!extent)
		return extent.GetError();

	constexpr float Least = 0.001f;
	const bool isFlat = FindRules(world).Rules.IsFlat;
	const vec3 half = extent->Box.HalfSize();
	const vec3 scale = glm::abs(FromMatrix(WorldMatrix(world, entity, session.Animations())).Scale);
	collider.Center = extent->Box.Center();
	// Round things stay round however their entity is stretched, so it is their size in the world that has to fit.
	const float across = isFlat ? scale.x : std::max(scale.x, scale.z);
	const float width = std::max(half.x * scale.x, isFlat ? 0 : half.z * scale.z);
	switch (collider.Shape)
	{
	case ColliderShape::Box:
		collider.Size = glm::max(vec3(vec2(half) * 2.0f, extent->HasMesh ? half.z * 2 : collider.Size.z), Least);
		break;
	case ColliderShape::Sphere:
		collider.Radius = std::max(std::max(width, half.y * scale.y) / std::max(across, scale.y), Least);
		break;
	case ColliderShape::Capsule:
		collider.Radius = std::max(width / across, Least);
		collider.Height = std::max(half.y * 2, Least);
		break;
	case ColliderShape::Polygon:
		if (extent->Edges.empty())
			return Error{std::format(
				"\"{}\" has no sprite that a Polygon could go around. A Box, Sphere or Capsule fits anything",
				world.NameOf(entity))};
		collider.Center = vec3(0);
		collider.Points = OutlineAround(extent->Edges, s_FittedPoints);
		break;
	case ColliderShape::Tiles:
	case ColliderShape::Convex:
	case ColliderShape::Mesh:
		break;
	}
	RoundAll(collider);
	if (collider.Shape == ColliderShape::Polygon)
		if (const Result<void> good = CheckOutline(collider.Points); !good)
			return Error{std::format("the Polygon around \"{}\" {}", world.NameOf(entity), good.GetError().Message)};
	return collider;
}

// What comes of a Convex or a Mesh, once all are there. It is worked out here already and kept, so a game that is
// played does not wait for it.
Result<Json> TellOfMeshes(Session& session, const World& world, Entity entity, const Collider& collider)
{
	const auto failure = [&](const std::string& what)
	{ return Error{std::format("\"{}\" cannot be made solid like this: {}", world.NameOf(entity), what)}; };
	if (collider.Shape == ColliderShape::Mesh)
		for (Entity at = entity; at != Entity::None && !world.Has<Character>(at); at = world.ParentOf(at))
			if (const Body* body = world.TryGet<Body>(at))
			{
				if (body->Kind == BodyKind::Dynamic)
					return failure(
						std::format("the Body of \"{}\" is Dynamic, and the triangles of a Mesh cannot fall. "
									"Take Convex, with EachPart if it has dents that count, or make the "
									"Body Kinematic or Static",
							world.NameOf(at)));
				break;
			}
	std::vector<MeshSource> sources;
	MeshFinder(world).Find(entity, collider, sources);
	const ShownMeshes shown{session.Assets().Kept<SolidMeshes>(), sources};
	const Result<SolidShape> solid =
		Measure(collider, WorldMatrix(world, entity, session.Animations()), FindRules(world).Rules.IsFlat, &shown);
	if (!solid)
		return failure(solid.GetError().Message);
	size_t corners = solid->Points.size(), triangles = 0;
	Json remarks = Json::MakeArray();
	for (const PlacedMesh& mesh : solid->Meshes)
	{
		corners += mesh.Solid->Points.size();
		triangles += mesh.Solid->Triangles.size();
		if (!mesh.Solid->Remark.empty())
			remarks.Append(mesh.Solid->Remark);
	}
	Json out = collider.Shape == ColliderShape::Convex ? Json::MakeObject({{"Corners", corners}})
													   : Json::MakeObject({{"Triangles", triangles}});
	if (!remarks.AsArray().empty())
		out.Set("Remarks", std::move(remarks));
	return out;
}

Result<Json> FitAll(Session& session, EditContext& edit, const FitArguments& arguments)
{
	std::vector<std::pair<Entity, Collider>> fitted;
	{
		const World& world = edit.Scene();
		const RenderScene scene = GatherScene(world, session.Animations());
		std::unordered_set<Entity> showing;
		for (const RenderThing& thing : scene.Things)
			showing.insert(thing.Source);
		for (const RenderFlat& flat : scene.Flats)
			showing.insert(flat.Source);
		const auto fit = [&](Entity entity, const std::vector<Entity>& parts) -> Result<void>
		{
			Result<Collider> collider = Fit(session, world, scene, entity, parts, arguments.Shape);
			session.Assets().CloseFiles();
			if (!collider)
				return collider.GetError();
			fitted.emplace_back(entity, collider.Take());
			return {};
		};
		for (const EntityId id : arguments.Entities)
		{
			const Result<Entity> entity = edit.Find(id);
			if (!entity)
				return entity.GetError();
			const std::vector<Entity> own = OwnOf(world, *entity);
			if (!arguments.EachPart)
			{
				if (const Result<void> good = fit(*entity, own); !good)
					return good.GetError();
				continue;
			}
			const size_t before = fitted.size();
			for (const Entity part : own)
				if (showing.contains(part))
					if (const Result<void> good = fit(part, {part}); !good)
						return good.GetError();
			if (fitted.size() == before)
				return Error{std::format("\"{}\" has no part that shows anything", world.NameOf(*entity))};
		}
	}
	for (const auto& [entity, collider] : fitted)
		edit.SetComponent(entity, collider);
	Json out = Json::MakeArray();
	for (const auto& [entity, collider] : fitted)
	{
		Json one = Json::MakeObject({{"Entity", edit.Scene().IdOf(entity).ToText()}, {"Collider", ToJson(collider)}});
		if (IsOfMeshes(collider.Shape))
		{
			Result<Json> told = TellOfMeshes(session, edit.Scene(), entity, collider);
			session.Assets().CloseFiles();
			if (!told)
				return told.GetError();
			one.Set("Solid", told.Take());
		}
		out.Append(std::move(one));
	}
	return Json::MakeObject({{"Entities", std::move(out)}});
}

} // namespace

void AddPhysicsCommands(CommandRegistry& commands, Session& session)
{
	commands.AddEdit<FitArguments>(
		{"Collider.Fit", "Fit collider",
			"Makes entities solid: gives each a Collider as large as what it shows with all that is below it, or makes "
			"the one it has that large. What of a sprite is empty does not count. For it to fall it needs a Body as "
			"well. Things of a simple form do best with a Box, Sphere or Capsule. A model of many parts that stays in "
			"its place becomes solid as a whole with the Shape Mesh on its topmost entity; to fall it takes Convex. "
			"Render.Screenshot with Colliders shows them."},
		[&](EditContext& edit, const FitArguments& arguments) { return FitAll(session, edit, arguments); });
	commands.AddQuery<RayArguments>(
		{"Physics.CastRay", "Cast a ray",
			"The first solid thing on the straight way from one place to another: the Entity with its Body or "
			"Character, or null if nothing is in the way, the Collider if that is on another entity, and where it is "
			"hit. What the ray begins in does not count. Asks the game while it is played, else the scene."},
		[&](const RayArguments& arguments) { return CastRay(session, arguments); });
	commands.AddQuery<OverlapArguments>(
		{"Physics.Overlap", "What is in a box",
			"Which solid things are in a box or reach into it, as when one asks whether there is room for something. "
			"Asks the game while it is played, else the scene."},
		[&](const OverlapArguments& arguments) { return FindInBox(session, arguments); });
	commands.AddQuery<ReadArguments>(
		{"Physics.Read", "Read physics",
			"What a body or a character in the game does: how fast it is, whether it is asleep or on the ground, and "
			"what it touched in the last step. A Normal points from the other thing towards it. Of a Joint how far it "
			"has gone, whom it holds with how much force, and why it holds nothing if it does not. Without an Entity: "
			"how much there is altogether, and which joints broke in the last step."},
		[&](const ReadArguments& arguments) { return ReadPhysics(session, arguments); });
}

} // namespace Engine::Editor
