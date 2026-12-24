#include "Engine/Physics/PhysicsComponents.h"

#include "Engine/Math/Outline.h"

#include <algorithm>
#include <format>

namespace Engine
{

void Describe(EnumBuilder<ColliderShape>& type)
{
	type.Name("ColliderShape");
	type.Value("Box", ColliderShape::Box, "As large as Size: in a flat scene a rectangle");
	type.Value("Sphere", ColliderShape::Sphere, "Of the Radius: in a flat scene a circle");
	type.Value("Capsule", ColliderShape::Capsule, "Upright and round at both ends: of the Radius and the Height");
	type.Value("Polygon", ColliderShape::Polygon, "Around its Points, in the entity's plane of X and Y");
	type.Value("Tiles", ColliderShape::Tiles,
		"All tiles of the TileMap beside it. Those whose texture's Sheet gives them another shape in TileShapes have "
		"that one; what should be seen but not be solid goes into another map");
	type.Value("Convex", ColliderShape::Convex,
		"The hull around a mesh, as if it were wrapped up tightly: for all that falls and has no simpler shape. What "
		"has dents or holes that count takes several colliders below one body");
	type.Value("Mesh", ColliderShape::Mesh,
		"The triangles of a mesh as they are, from the side where one sees them: for levels, landscapes and all that "
		"stays where it is. A body with one has to be Kinematic or Static");
}

void Describe(StructBuilder<Collider>& type)
{
	type.Name("Collider")
		.Note("Makes the entity solid. It is a part of the Body on it or above it; without one it is a part of the "
			  "world that others bump into. Collider.Fit makes it as large as what the entity shows");
	type.Field("Shape", &Collider::Shape);
	type.Field("Center", &Collider::Center,
		{.Note = "From the entity", .Unit = "m", .GoesWith = "Shape: Box, Sphere, Capsule, Polygon"});
	type.Field("Size", &Collider::Size,
		{.Note = "From side to side of a Box. Of a Polygon and of Tiles only Z counts: how thick they are. A flat "
				 "scene does not ask for Z",
			.Unit = "m",
			.Min = 0.001,
			.GoesWith = "Shape: Box, Polygon, Tiles"});
	type.Field("Radius", &Collider::Radius, {.Unit = "m", .Min = 0.001, .GoesWith = "Shape: Sphere, Capsule"});
	type.Field("Height", &Collider::Height,
		{.Note = "Along Y, with its round ends. Less than twice the Radius makes it a Sphere",
			.Unit = "m",
			.Min = 0.001,
			.GoesWith = "Shape: Capsule"});
	type.Field("Points", &Collider::Points,
		{.Note = "Its corners one after the other, 3 to 32, without a dent. For another shape take several colliders "
				 "on entities below the body",
			.Unit = "m",
			.GoesWith = "Shape: Polygon"});
	type.Field("Mesh", &Collider::Mesh,
		{.Note = "What it is made from: a simple mesh can stand in for a detailed one. Null: what the entity shows, "
				 "together with all below it that has no Collider, Body or Character of its own, so that one collider "
				 "makes a whole model solid. What bones move is left out",
			.AssetKind = "Mesh",
			.GoesWith = "Shape: Convex, Mesh"});
	type.Field("Friction", &Collider::Friction,
		{.Note = "0: like ice, 1: like rubber. Of two that touch, the root of both multiplied counts",
			.Min = 0,
			.Max = 10});
	type.Field("Bounce", &Collider::Bounce,
		{.Note = "0: it stays down, 1: it springs back as fast as it came. Of two that touch, the greater one counts",
			.Min = 0,
			.Max = 1});
	type.Field("IsTrigger", &Collider::IsTrigger,
		{.Note = "It stops nothing and only tells what is in it: for coins, doors and the ends of levels. A Mesh "
				 "notices "
				 "only what touches its triangles, not what is inside"});
	type.Field("IsOneWay", &Collider::IsOneWay,
		{.Note = "It carries what comes from above, the way of its Y, and lets everything else through: for platforms "
				 "that one can jump up to from below"});
	type.Field("Layer", &Collider::Layer,
		{.Note = "One of the project's CollisionLayers, which say what passes through what. Empty: it meets "
				 "everything"});
	type.Check(
		[](const Collider& collider) -> Result<void>
		{
			if (collider.Shape != ColliderShape::Polygon)
				return {};
			if (const Result<void> good = CheckOutline(collider.Points); !good)
				return Error{std::format("the Polygon {}", good.GetError().Message)};
			return {};
		});
}

void Describe(EnumBuilder<BodyKind>& type)
{
	type.Name("BodyKind");
	type.Value("Dynamic", BodyKind::Dynamic, "It falls, is pushed and pushes others");
	type.Value("Kinematic", BodyKind::Kinematic,
		"It goes only as its Velocity, an animation or a script moves it, and nothing stops it: for lifts and doors");
	type.Value("Static", BodyKind::Static, "It stays where it is");
}

void Describe(StructBuilder<Body>& type)
{
	type.Name("Body").Note(
		"Lets the entity move by the laws of physics, together with all Colliders on it and below it. In a flat scene "
		"it moves in the plane of X and Y and turns around Z only");
	type.Field("Kind", &Body::Kind);
	type.Field("Mass", &Body::Mass, {.Unit = "kg", .Min = 0.001, .Max = 1e6});
	type.Field("GravityScale", &Body::GravityScale, {.Note = "0: it floats, below 0 it rises"});
	type.Field("Damping", &Body::Damping,
		{.Note = "What slows it down everywhere, like air. 0: nothing", .Min = 0, .Max = 100});
	type.Field("AngularDamping", &Body::AngularDamping, {.Note = "The same for its turning", .Min = 0, .Max = 100});
	type.Field("CanTurn", &Body::CanTurn, {.Note = "False: it always stands as it does, whatever hits it"});
	type.Field("IsFast", &Body::IsFast,
		{.Note = "For bullets: it is stopped also by what is thinner than the way it goes in one step. Costs more"});
	type.Field("Velocity", &Body::Velocity, {.Note = "What it begins with, and in a game what it has", .Unit = "m/s"});
	type.Field("AngularVelocity", &Body::AngularVelocity,
		{.Note = "How it turns around each axis of the world. In a flat scene only Z counts", .Unit = "degrees/s"});
}

void Describe(StructBuilder<Character>& type)
{
	type.Name("Character")
		.Note("A figure that is steered by its Velocity: it walks, climbs steps, slides along walls, rides on what "
			  "moves under it and never falls over. Its shape is the Collider beside it, a Box, Sphere or Capsule. It "
			  "needs no Body");
	type.Field("Velocity", &Character::Velocity,
		{.Note = "Where it goes, seen from what it stands on. A script sets X to walk and, when it is on the ground, "
				 "Y to jump; gravity and what is in its way change it",
			.Unit = "m/s"});
	type.Field("GravityScale", &Character::GravityScale, {.Note = "0: it flies"});
	type.Field("MaxSlope", &Character::MaxSlope,
		{.Note = "Slides down what is steeper", .Unit = "degrees", .Min = 0, .Max = 89});
	type.Field("StepHeight", &Character::StepHeight,
		{.Note = "Walks up and down steps of this height without a jump", .Unit = "m", .Min = 0});
	type.Field(
		"Mass", &Character::Mass, {.Note = "Weighs down on what it stands on", .Unit = "kg", .Min = 0, .Max = 1e6});
	type.Field("Strength", &Character::Strength,
		{.Note = "How hard it pushes bodies that are in its way. 0: they are walls to it", .Unit = "N", .Min = 0});
}

void Describe(StructBuilder<PhysicsRules>& type)
{
	type.Name("PhysicsRules")
		.Note("How bodies move in this scene. One is enough; without one gravity is that of the earth");
	type.Field(
		"Gravity", &PhysicsRules::Gravity, {.Note = "0, 0, 0 for a game that is seen from above", .Unit = "m/s²"});
	type.Field("IsFlat", &PhysicsRules::IsFlat,
		{.Note = "For a 2D game. Everything collides as if it lay in the plane of X and Y at Z = 0, wherever its Z is, "
				 "and turns around Z only"});
}

void Describe(StructBuilder<CollisionLayer>& type)
{
	type.Name("CollisionLayer");
	type.Field("Name", &CollisionLayer::Name, {.Note = "What Collider.Layer calls it", .IsRequired = true});
	type.Field("Ignores", &CollisionLayer::Ignores,
		{.Note =
				"The names of layers it passes through, its own as well if it is meant. One of the two has to say so"});
}

Result<void> CheckLayers(const std::vector<CollisionLayer>& layers)
{
	if (layers.size() > CollisionLayer::Most)
		return Error{
			std::format("there can be {} CollisionLayers at most, not {}", CollisionLayer::Most, layers.size())};
	for (size_t i = 0; i < layers.size(); i++)
	{
		if (layers[i].Name.empty())
			return Error{std::format("CollisionLayers[{}] needs a Name", i)};
		if (std::ranges::find(layers.begin(), layers.begin() + static_cast<std::ptrdiff_t>(i), layers[i].Name,
				&CollisionLayer::Name) != layers.begin() + static_cast<std::ptrdiff_t>(i))
			return Error{std::format("two CollisionLayers are named \"{}\"", layers[i].Name)};
		for (const std::string& name : layers[i].Ignores)
			if (std::ranges::find(layers, name, &CollisionLayer::Name) == layers.end())
				return Error{std::format(
					"the CollisionLayer \"{}\" ignores \"{}\", which is not among them", layers[i].Name, name)};
	}
	return {};
}

} // namespace Engine
