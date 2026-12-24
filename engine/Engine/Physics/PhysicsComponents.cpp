#include "Engine/Physics/PhysicsComponents.h"

#include "Engine/Math/Outline.h"

#include <algorithm>
#include <cmath>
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
		{.Note = "It stops nothing and only tells what is in it: for coins, doors and the ends of levels. A Mesh tells "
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

void Describe(EnumBuilder<JointKind>& type)
{
	type.Name("JointKind");
	type.Value("Fixed", JointKind::Fixed, "The two are as one, until it breaks");
	type.Value("Hinge", JointKind::Hinge, "It turns around the Axis: for doors, wheels and planks of a bridge");
	type.Value("Slider", JointKind::Slider, "It goes along the Axis and does not turn: for lifts, drawers and pistons");
	type.Value("Ball", JointKind::Ball, "It turns every way around the Position: for chains, lamps and trailers");
	type.Value("Distance", JointKind::Distance,
		"The Position and the OtherPosition stay as far apart as they are when the game begins: a rod. With HasLimits "
		"a rope, with a Frequency a spring");
}

void Describe(EnumBuilder<JointMotor>& type)
{
	type.Name("JointMotor");
	type.Value("Off", JointMotor::Off, "It moves freely");
	type.Value("Speed", JointMotor::Speed, "It keeps the Speed. With a Speed of 0 it is a brake");
	type.Value("Target", JointMotor::Target, "It goes to the Target and stays there");
}

void Describe(StructBuilder<Joint>& type)
{
	type.Name("Joint").Note(
		"Holds the Body on this entity, or on the nearest one above it, to another body or to the world. An entity "
		"that is held in several places has more of them on entities below it. What counts as 0 is how the two stand "
		"when the game begins, so place them as they belong together. In a flat scene it holds in the plane of X and "
		"Y");
	type.Field("Kind", &Joint::Kind);
	type.Field("Other", &Joint::Other,
		{.Note = "What it is held to: an entity with a Body, or below one, or with a Collider alone. Null: the world"});
	type.Field("Position", &Joint::Position,
		{.Note = "Where it holds, from its entity: at the edge of a door, in the middle of a wheel", .Unit = "m"});
	type.Field("Axis", &Joint::Axis,
		{.Note = "What a Hinge turns around, a Slider goes along and the cone of a Ball is around, from its entity. In "
				 "a flat scene a Hinge always turns around Z, counter-clockwise, or clockwise if the Z of its Axis is "
				 "below 0",
			.GoesWith = "Kind: Hinge, Slider, Ball"});
	type.Field("OtherPosition", &Joint::OtherPosition,
		{.Note = "Its other end, from the Other or, without one, in the world",
			.Unit = "m",
			.GoesWith = "Kind: Distance"});
	type.Field("HasLimits", &Joint::HasLimits,
		{.Note = "It goes no farther than Least and Most", .GoesWith = "Kind: Hinge, Slider, Ball, Distance"});
	type.Field("Least", &Joint::Least,
		{.Note = "In degrees, or in metres for a Slider and a Distance. 0 or below, of a Distance 0 or above",
			.GoesWith = "Kind: Hinge, Slider, Distance; HasLimits: true"});
	type.Field("Most", &Joint::Most,
		{.Note = "In degrees, or in metres for a Slider and a Distance. Of a Ball how far it can bend away from its "
				 "Axis. Of a Distance 0 means as far apart as they are when the game begins: a rope that is just taut",
			.GoesWith = "Kind: Hinge, Slider, Ball, Distance; HasLimits: true"});
	type.Field("Frequency", &Joint::Frequency,
		{.Note =
				"0: its limits, or the length of a Distance, are hard. Above: they give way like a spring that swings "
				"so often in a second. 1 is soft, 5 firm. A Slider with limits of 0 and 0 is the suspension of a wheel",
			.Unit = "Hz",
			.Min = 0,
			.Max = 30,
			.GoesWith = "Kind: Hinge, Slider, Distance"});
	type.Field("Damping", &Joint::Damping,
		{.Note = "Of that spring. 0: it swings on and on, 1: it comes back without swinging",
			.Min = 0,
			.Max = 10,
			.GoesWith = "Kind: Hinge, Slider, Distance"});
	type.Field("Motor", &Joint::Motor, {.GoesWith = "Kind: Hinge, Slider"});
	type.Field("Speed", &Joint::Speed,
		{.Note = "In degrees/s, or in m/s for a Slider. Below 0 the other way. With a Target how fast it goes there at "
				 "most; 0: as fast as it can",
			.GoesWith = "Kind: Hinge, Slider; Motor: Speed, Target"});
	type.Field("Target", &Joint::Target,
		{.Note = "In degrees, or in metres for a Slider. A script opens a door or calls a lift by changing it",
			.GoesWith = "Kind: Hinge, Slider; Motor: Target"});
	type.Field("Strength", &Joint::Strength,
		{.Note = "What the motor can do at most, in N m, or in N for a Slider. To lift something it takes more than 10 "
				 "N for each kg",
			.Min = 0,
			.Max = 1e9,
			.GoesWith = "Kind: Hinge, Slider; Motor: Speed, Target"});
	type.Field("BreakForce", &Joint::BreakForce,
		{.Note = "It breaks when it has to hold more than this. 0: never. Physics.Read tells how much it holds in a "
				 "game",
			.Unit = "N",
			.Min = 0});
	type.Field("BreakTorque", &Joint::BreakTorque,
		{.Note = "The same for what bends or twists it. 0: never",
			.Unit = "N m",
			.Min = 0,
			.GoesWith = "Kind: Fixed, Hinge, Slider, Ball"});
	type.Field("Collides", &Joint::Collides,
		{.Note = "True: the two bump into each other. Otherwise they pass through each other, as a door does with the "
				 "frame that it is held to"});
	type.Check(CheckJoint);
}

Result<void> CheckJoint(const Joint& joint)
{
	const auto isNumber = [](float value) { return std::isfinite(value); };
	const auto isPlace = [](const vec3& value) { return glm::all(glm::lessThanEqual(glm::abs(value), vec3(1e5f))); };
	if (!isPlace(joint.Position) || !isPlace(joint.OtherPosition) || !isPlace(joint.Axis))
		return Error{"its Position, Axis and OtherPosition have to be numbers, and no farther away than 100 km"};
	for (const float value : {joint.Least, joint.Most, joint.Speed, joint.Target})
		if (!isNumber(value))
			return Error{"Least, Most, Speed and Target have to be numbers"};
	for (const float value : {joint.Frequency, joint.Damping, joint.Strength, joint.BreakForce, joint.BreakTorque})
		if (!isNumber(value) || value < 0)
			return Error{"Frequency, Damping, Strength, BreakForce and BreakTorque have to be 0 or above"};
	const bool hasAxis = joint.Kind != JointKind::Fixed && joint.Kind != JointKind::Distance;
	if (hasAxis && glm::length(joint.Axis) < 1e-6f)
		return Error{"the Axis has no length"};
	if (!joint.HasLimits || joint.Kind == JointKind::Fixed)
		return {};
	if (joint.Kind == JointKind::Distance)
	{
		if (joint.Least < 0 || joint.Most < 0)
			return Error{"Least and Most of a Distance have to be 0 or above"};
		if (joint.Most > 0 && joint.Least > joint.Most)
			return Error{"the Least distance is above the Most"};
		return {};
	}
	if ((joint.Least > 0 && joint.Kind != JointKind::Ball) || joint.Most < 0)
		return Error{"Least has to be 0 or below and Most 0 or above, because 0 is how the two stand when the game "
					 "begins"};
	return {};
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
