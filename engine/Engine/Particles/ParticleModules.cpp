#include "Engine/Particles/ParticleModules.h"

#include <array>
#include <cassert>
#include <cmath>

namespace Engine
{

// --- what each takes ---

void Describe(StructBuilder<LifeModule>& type)
{
	type.Name("LifeModule");
	type.Field("Seconds", &LifeModule::Seconds, {.Note = "How long each lives", .Unit = "s", .Min = 0});
}

void Describe(EnumBuilder<ParticleShape>& type)
{
	type.Name("ParticleShape");
	type.Value("Point", ParticleShape::Point, "All in one place");
	type.Value("Sphere", ParticleShape::Sphere);
	type.Value("Box", ParticleShape::Box);
	type.Value("Cylinder", ParticleShape::Cylinder, "Upright. With a Height of 0 a disc");
	type.Value("Ring", ParticleShape::Ring, "Lies on the ground, as thick as Thickness");
}

void Describe(StructBuilder<ShapeModule>& type)
{
	type.Name("ShapeModule");
	type.Field("Shape", &ShapeModule::Shape);
	type.Field("Radius", &ShapeModule::Radius, {.Unit = "m", .Min = 0, .GoesWith = "Shape: Sphere, Cylinder, Ring"});
	type.Field("Thickness", &ShapeModule::Thickness,
		{.Note = "Half of what the ring itself is across", .Unit = "m", .Min = 0, .GoesWith = "Shape: Ring"});
	type.Field("Height", &ShapeModule::Height, {.Unit = "m", .Min = 0, .GoesWith = "Shape: Cylinder"});
	type.Field("Size", &ShapeModule::Size, {.Unit = "m", .Min = 0, .GoesWith = "Shape: Box"});
	type.Field("IsHollow", &ShapeModule::IsHollow,
		{.Note = "Only on its surface, and not inside as well", .GoesWith = "Shape: Sphere, Box, Cylinder"});
	type.Field("Offset", &ShapeModule::Offset, {.Note = "From the source", .Unit = "m"});
}

void Describe(StructBuilder<VelocityModule>& type)
{
	type.Name("VelocityModule");
	type.Field("Velocity", &VelocityModule::Velocity, {.Note = "Along the source's axes", .Unit = "m/s"});
}

void Describe(StructBuilder<ConeModule>& type)
{
	type.Name("ConeModule");
	type.Field("Speed", &ConeModule::Speed, {.Unit = "m/s"});
	type.Field("Axis", &ConeModule::Axis, {.Note = "Its middle, along the source's axes"});
	type.Field("Angle", &ConeModule::Angle,
		{.Note = "From the axis to its side. 180: to all sides", .Unit = "degrees", .Min = 0, .Max = 180});
}

void Describe(StructBuilder<OutwardModule>& type)
{
	type.Name("OutwardModule");
	type.Field("Speed", &OutwardModule::Speed, {.Note = "Below 0: inward", .Unit = "m/s"});
}

void Describe(StructBuilder<InheritModule>& type)
{
	type.Name("InheritModule");
	type.Field("Share", &InheritModule::Share, {.Note = "Of the source's own velocity: 1 for all of it"});
}

void Describe(StructBuilder<SizeModule>& type)
{
	type.Name("SizeModule");
	type.Field("Size", &SizeModule::Size,
		{.Note = "At the start: metres across; of a mesh: how many times as large as it is. In Update: a factor, by "
				 "which what it began with is multiplied",
			.Min = 0});
}

void Describe(StructBuilder<ColorModule>& type)
{
	type.Name("ColorModule");
	type.Field("Color", &ColorModule::Color,
		{.Note = "With the opacity last; more than 1 glows. In Update what it began with is multiplied with it"});
}

void Describe(StructBuilder<TurnModule>& type)
{
	type.Name("TurnModule");
	type.Field("Degrees", &TurnModule::Degrees,
		{.Note = "In its picture; of a mesh around an axis of its own that chance chooses", .Unit = "degrees"});
}

void Describe(StructBuilder<SpinModule>& type)
{
	type.Name("SpinModule");
	type.Field("Speed", &SpinModule::Speed, {.Note = "How fast it turns", .Unit = "degrees/s"});
}

void Describe(StructBuilder<FrameModule>& type)
{
	type.Name("FrameModule");
	type.Field("Frame", &FrameModule::Frame, {.Note = "Of a texture with several pictures: which, from 0", .Min = 0});
}

void Describe(StructBuilder<ForceModule>& type)
{
	type.Name("ForceModule");
	type.Field("Acceleration", &ForceModule::Acceleration,
		{.Note = "Along the world's axes, whichever way the source is turned", .Unit = "m/s\xC2\xB2"});
}

void Describe(StructBuilder<DragModule>& type)
{
	type.Name("DragModule");
	type.Field("Drag", &DragModule::Drag,
		{.Note = "How fast it becomes as fast as the air: at 1 a third of the difference is left after a second",
			.Min = 0});
	type.Field("Wind", &DragModule::Wind, {.Note = "How the air moves, along the world's axes", .Unit = "m/s"});
}

void Describe(StructBuilder<NoiseModule>& type)
{
	type.Name("NoiseModule");
	type.Field("Strength", &NoiseModule::Strength, {.Unit = "m/s\xC2\xB2"});
	type.Field("Swirls", &NoiseModule::Swirls, {.Note = "How large they are", .Unit = "m", .Min = 0.01});
	type.Field("Speed", &NoiseModule::Speed, {.Note = "How fast they become others", .Min = 0});
}

void Describe(StructBuilder<VortexModule>& type)
{
	type.Name("VortexModule");
	type.Field("Strength", &VortexModule::Strength, {.Note = "Around the axis", .Unit = "m/s\xC2\xB2"});
	type.Field("Pull", &VortexModule::Pull, {.Note = "Toward the axis", .Unit = "m/s\xC2\xB2"});
	type.Field("Axis", &VortexModule::Axis, {.Note = "Along the source's axes"});
	type.Field("Center", &VortexModule::Center, {.Note = "From the source", .Unit = "m"});
}

void Describe(StructBuilder<AttractModule>& type)
{
	type.Name("AttractModule");
	type.Field("Strength", &AttractModule::Strength, {.Note = "Below 0 it pushes away", .Unit = "m/s\xC2\xB2"});
	type.Field("Center", &AttractModule::Center, {.Note = "From the source", .Unit = "m"});
	type.Field("Radius", &AttractModule::Radius,
		{.Note = "Farther away it is not felt, and near that only weakly. 0: everywhere the same",
			.Unit = "m",
			.Min = 0});
	type.Field("EndsWithin", &AttractModule::EndsWithin,
		{.Note = "What comes this near to the center is gone. 0: nothing is", .Unit = "m", .Min = 0});
}

void Describe(StructBuilder<SpeedLimitModule>& type)
{
	type.Name("SpeedLimitModule");
	type.Field("Speed", &SpeedLimitModule::Speed, {.Unit = "m/s", .Min = 0});
}

void Describe(StructBuilder<SizeBySpeedModule>& type)
{
	type.Name("SizeBySpeedModule");
	type.Field("Factor", &SizeBySpeedModule::Factor, {.Note = "By which it is larger at that Speed", .Min = 0});
	type.Field(
		"Speed", &SizeBySpeedModule::Speed, {.Note = "At rest it is as large as it is", .Unit = "m/s", .Min = 0.01});
}

void Describe(StructBuilder<FramesModule>& type)
{
	type.Name("FramesModule");
	type.Field("First", &FramesModule::First, {.Note = "Added to what a Frame at the start says", .Min = 0});
	type.Field("Count", &FramesModule::Count, {.Note = "0: all there are after the first", .Min = 0});
	type.Field("OverLife", &FramesModule::OverLife, {.Note = "In step with its life, and not by the clock"});
	type.Field("Rounds", &FramesModule::Rounds, {.Note = "In a life", .Min = 0, .GoesWith = "OverLife: true"});
	type.Field("FramesPerSecond", &FramesModule::FramesPerSecond, {.Min = 0, .GoesWith = "OverLife: false"});
}

void Describe(EnumBuilder<ParticleObstacle>& type)
{
	type.Name("ParticleObstacle");
	type.Value(
		"Scene", ParticleObstacle::Scene, "Everything solid that the camera sees. What it does not see is no obstacle");
	type.Value("Ground", ParticleObstacle::Ground, "A level plane at a Height of the world");
}

void Describe(EnumBuilder<ParticleImpact>& type)
{
	type.Name("ParticleImpact");
	type.Value("Bounce", ParticleImpact::Bounce);
	type.Value("Stay", ParticleImpact::Stay, "It rests where it hit until its life ends");
	type.Value("End", ParticleImpact::End, "It is gone");
}

void Describe(StructBuilder<CollideModule>& type)
{
	type.Name("CollideModule");
	type.Field("With", &CollideModule::With);
	type.Field("Height", &CollideModule::Height, {.Unit = "m", .GoesWith = "With: Ground"});
	type.Field("Thickness", &CollideModule::Thickness,
		{.Note = "How far behind what is seen one is taken to be in it. Farther behind it passes",
			.Unit = "m",
			.Min = 0.01,
			.GoesWith = "With: Scene"});
	type.Field("Then", &CollideModule::Then);
	type.Field("Bounce", &CollideModule::Bounce,
		{.Note = "How much of its speed comes back", .Min = 0, .GoesWith = "Then: Bounce"});
	type.Field("Friction", &CollideModule::Friction,
		{.Note = "How much of its speed along the surface is lost each time",
			.Min = 0,
			.Max = 1,
			.GoesWith = "Then: Bounce"});
	type.Field("Radius", &CollideModule::Radius, {.Note = "Of its ball, against its size", .Min = 0});
}

// --- how it is written for the card ---

namespace
{

float FromBool(bool isOn)
{
	return isOn ? 1.0f : 0.0f;
}

vec3 AxisOf(vec3 axis)
{
	const float length = glm::length(axis);
	return length > 1e-6f ? axis / length : vec3(0, 1, 0);
}

PackedParticleInput InRadians(PackedParticleInput input)
{
	input.A *= glm::radians(1.0f);
	input.B *= glm::radians(1.0f);
	return input; // Also of a curve: it is multiplied with A.
}

template <class T>
ParticleModuleInfo Info(ParticleModuleKind kind, const char* name, const char* group, const char* note, bool isForStart,
	bool isForUpdate, void (*pack)(const T& values, PackedParticleModule& out, ParticleInputs& inputs))
{
	return {.Kind = kind,
		.Name = name,
		.Group = group,
		.Note = note,
		.IsForStart = isForStart,
		.IsForUpdate = isForUpdate,
		.Values = &TypeOf<T>(),
		.Pack = [pack](const void* values, PackedParticleModule& out, ParticleInputs& inputs)
		{ pack(*static_cast<const T*>(values), out, inputs); }};
}

std::array<ParticleModuleInfo, static_cast<size_t>(ParticleModuleKind::Count)> MakeInfos()
{
	using K = ParticleModuleKind;
	using Out = PackedParticleModule;
	using In = ParticleInputs;
	return {
		Info<LifeModule>(K::Life, "Life", "Particle", "How long each one lives", true, false,
			[](const LifeModule& v, Out& out, In& in) { out.Inputs[0] = in.Pack(v.Seconds); }),
		Info<ShapeModule>(K::Shape, "Shape", "Place", "Where they begin: in or on a body around the source", true,
			false,
			[](const ShapeModule& v, Out& out, In& in)
			{
				const vec3 size = v.Shape == ParticleShape::Box    ? v.Size * 0.5f
								  : v.Shape == ParticleShape::Ring ? vec3(v.Radius, v.Thickness, 0)
																   : vec3(v.Radius, v.Height * 0.5f, 0);
				out.P0 = vec4(size, static_cast<float>(v.Shape));
				out.P1.x = FromBool(v.IsHollow);
				out.Inputs[0] = in.Pack(v.Offset);
			}),
		Info<VelocityModule>(K::Velocity, "Velocity", "Velocity", "Gives them a velocity", true, false,
			[](const VelocityModule& v, Out& out, In& in) { out.Inputs[0] = in.Pack(v.Velocity); }),
		Info<ConeModule>(K::Cone, "Velocity in a Cone", "Velocity", "Sends them out in a cone", true, false,
			[](const ConeModule& v, Out& out, In& in)
			{
				out.P0 = vec4(AxisOf(v.Axis), std::cos(glm::radians(v.Angle)));
				out.Inputs[0] = in.Pack(v.Speed);
			}),
		Info<OutwardModule>(K::Outward, "Velocity Outward", "Velocity",
			"Sends them away from the source, each to where it is. Belongs below a Shape", true, false,
			[](const OutwardModule& v, Out& out, In& in) { out.Inputs[0] = in.Pack(v.Speed); }),
		Info<InheritModule>(K::Inherit, "Inherit Velocity", "Velocity",
			"Gives them the velocity of a source that moves", true, false,
			[](const InheritModule& v, Out& out, In& in) { out.Inputs[0] = in.Pack(v.Share); }),
		Info<SizeModule>(K::Size, "Size", "Look", "How large they are, or in Update how that changes", true, true,
			[](const SizeModule& v, Out& out, In& in) { out.Inputs[0] = in.Pack(v.Size); }),
		Info<ColorModule>(K::Color, "Colour", "Look", "Their colour and opacity, or in Update how those change", true,
			true, [](const ColorModule& v, Out& out, In& in) { out.Inputs[0] = in.Pack(v.Color); }),
		Info<TurnModule>(K::Turn, "Turn", "Look", "Which way up they begin", true, false,
			[](const TurnModule& v, Out& out, In& in) { out.Inputs[0] = InRadians(in.Pack(v.Degrees)); }),
		Info<SpinModule>(K::Spin, "Spin", "Look", "How fast they turn, or in Update: turns them", true, true,
			[](const SpinModule& v, Out& out, In& in) { out.Inputs[0] = InRadians(in.Pack(v.Speed)); }),
		Info<FrameModule>(K::Frame, "Frame", "Look", "Which picture of a sheet they show", true, false,
			[](const FrameModule& v, Out& out, In& in) { out.Inputs[0] = in.Pack(v.Frame); }),
		Info<ForceModule>(K::Force, "Force", "Forces", "The same everywhere: gravity, or smoke that rises", false, true,
			[](const ForceModule& v, Out& out, In& in) { out.Inputs[0] = in.Pack(v.Acceleration); }),
		Info<DragModule>(K::Drag, "Drag and Wind", "Forces", "The air holds them back, or takes them along", false,
			true,
			[](const DragModule& v, Out& out, In& in)
			{
				out.Inputs[0] = in.Pack(v.Drag);
				out.Inputs[1] = in.Pack(v.Wind);
			}),
		Info<NoiseModule>(K::Noise, "Turbulence", "Forces", "Swirls that never bunch them up", false, true,
			[](const NoiseModule& v, Out& out, In& in)
			{
				out.P0 = vec4(1 / std::max(v.Swirls, 0.01f), v.Speed, 0, 0);
				out.Inputs[0] = in.Pack(v.Strength);
			}),
		Info<VortexModule>(K::Vortex, "Vortex", "Forces", "Takes them around an axis", false, true,
			[](const VortexModule& v, Out& out, In& in)
			{
				out.P0 = vec4(AxisOf(v.Axis), 0);
				out.P1 = vec4(v.Center, 0);
				out.Inputs[0] = in.Pack(v.Strength);
				out.Inputs[1] = in.Pack(v.Pull);
			}),
		Info<AttractModule>(K::Attract, "Attraction", "Forces", "Pulls them toward a place", false, true,
			[](const AttractModule& v, Out& out, In& in)
			{
				out.P0 = vec4(v.Radius, v.EndsWithin, 0, 0);
				out.P1 = vec4(v.Center, 0);
				out.Inputs[0] = in.Pack(v.Strength);
			}),
		Info<SpeedLimitModule>(K::SpeedLimit, "Speed Limit", "Velocity", "None gets faster than this", false, true,
			[](const SpeedLimitModule& v, Out& out, In& in) { out.Inputs[0] = in.Pack(v.Speed); }),
		Info<SizeBySpeedModule>(K::SizeBySpeed, "Size by Speed", "Look", "The faster, the larger or the smaller", false,
			true,
			[](const SizeBySpeedModule& v, Out& out, In& in)
			{
				out.P0.x = 1 / std::max(v.Speed, 0.01f);
				out.Inputs[0] = in.Pack(v.Factor);
			}),
		Info<FramesModule>(K::Frames, "Play Frames", "Look", "Plays the pictures of a sheet one after the other", false,
			true,
			[](const FramesModule& v, Out& out, In&)
			{
				out.P0 = vec4(static_cast<float>(v.First), static_cast<float>(v.Count),
					v.OverLife ? v.Rounds : v.FramesPerSecond, FromBool(v.OverLife));
			}),
		Info<CollideModule>(K::Collide, "Collision", "Forces",
			"With what the camera sees, or with the ground. Comes after all others, wherever it stands", false, true,
			[](const CollideModule& v, Out& out, In& in)
			{
				out.P0 = vec4(static_cast<float>(v.With), v.With == ParticleObstacle::Ground ? v.Height : v.Thickness,
					static_cast<float>(v.Then), v.Radius);
				out.Inputs[0] = in.Pack(v.Bounce);
				out.Inputs[1] = in.Pack(v.Friction);
			}),
	};
}

// What is as it comes is left out, also inside of values.
Json Differences(const Type& type, const void* values, const void* standard)
{
	Json out = Json::MakeObject();
	for (const Field& field : type.Fields)
	{
		const void* value = static_cast<const std::byte*>(values) + field.Offset;
		const void* usual = static_cast<const std::byte*>(standard) + field.Offset;
		if (!AreEqual(*field.ValueType, value, usual))
			out.Set(field.Name, ToJson(*field.ValueType, value));
	}
	return out;
}

} // namespace

const ParticleModuleInfo& InfoOf(ParticleModuleKind kind)
{
	static const auto infos = MakeInfos();
	assert(kind < ParticleModuleKind::Count && infos[static_cast<size_t>(kind)].Kind == kind);
	return infos[static_cast<size_t>(kind)];
}

Json WithoutStandards(ParticleModuleKind kind, const void* values)
{
	const Type& type = *InfoOf(kind).Values;
	const AnyValue standard(type);
	Json out = Differences(type, values, standard.Data());
	// A value starts from nothing when it is read, not from what the module comes with. So all of it that counts is
	// written, and nothing else.
	for (Json::Member& member : out.AsObject())
	{
		const Field& field = *type.FindField(member.Name);
		if (field.ValueType->Kind != TypeKind::Struct)
			continue;
		const AnyValue plain(*field.ValueType);
		Json inner = Differences(*field.ValueType, static_cast<const std::byte*>(values) + field.Offset, plain.Data());
		std::erase_if(inner.AsObject(),
			[&](const Json::Member& part)
			{
				return !Counts(*field.ValueType, *field.ValueType->FindField(part.Name),
					static_cast<const std::byte*>(values) + field.Offset);
			});
		member.Value = std::move(inner);
	}
	return out;
}

ParticleModule MakeParticleModule(ParticleModuleKind kind, const Json& values)
{
	ParticleModule module{.Kind = kind};
	AnyValue all(*InfoOf(kind).Values);
	[[maybe_unused]] const Result<void> good = SetFields(all.GetType(), all.Data(), values, "Values");
	assert(good);
	module.Values = WithoutStandards(kind, all.Data());
	return module;
}

} // namespace Engine
