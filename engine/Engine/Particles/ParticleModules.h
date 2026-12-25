#pragma once
// What can be done to particles: for each kind of module the values it takes, where it may stand, and how it is written
// for the graphics card (Shaders/ParticleMotion.hlsl carries it out).
#include "Engine/Particles/ParticleEffect.h"
#include "Engine/Reflect/Value.h"

#include <functional>
#include <span>

namespace Engine
{

// Of these a module takes what its kind says. They are described types like any other, so files, the editor and the
// automation interface know them.
struct LifeModule
{
	ParticleNumber Seconds = ParticleNumber::Always(1);
};
void Describe(StructBuilder<LifeModule>& type);

enum class ParticleShape : uint8_t
{
	Point,
	Sphere,
	Box,
	Cylinder,
	Ring,
};
void Describe(EnumBuilder<ParticleShape>& type);

struct ShapeModule
{
	ParticleShape Shape = ParticleShape::Sphere;
	float Radius = 0.5f;
	float Thickness = 0;
	float Height = 1;
	vec3 Size{1.0f};
	bool IsHollow = false;
	ParticleVector Offset;
};
void Describe(StructBuilder<ShapeModule>& type);

struct VelocityModule
{
	ParticleVector Velocity = ParticleVector::Always({0, 1, 0});
};
void Describe(StructBuilder<VelocityModule>& type);

struct ConeModule
{
	ParticleNumber Speed = ParticleNumber::Always(3);
	vec3 Axis{0, 1, 0};
	float Angle = 20;
};
void Describe(StructBuilder<ConeModule>& type);

struct OutwardModule
{
	ParticleNumber Speed = ParticleNumber::Always(3);
};
void Describe(StructBuilder<OutwardModule>& type);

struct InheritModule
{
	ParticleNumber Share = ParticleNumber::Always(1);
};
void Describe(StructBuilder<InheritModule>& type);

struct SizeModule
{
	ParticleNumber Size = ParticleNumber::Always(0.1f);
};
void Describe(StructBuilder<SizeModule>& type);

struct ColorModule
{
	ParticleColor Color;
};
void Describe(StructBuilder<ColorModule>& type);

struct TurnModule
{
	ParticleNumber Degrees = ParticleNumber::Between(0, 360);
};
void Describe(StructBuilder<TurnModule>& type);

struct SpinModule
{
	ParticleNumber Speed = ParticleNumber::Between(-90, 90);
};
void Describe(StructBuilder<SpinModule>& type);

struct FrameModule
{
	ParticleNumber Frame;
};
void Describe(StructBuilder<FrameModule>& type);

struct ForceModule
{
	ParticleVector Acceleration = ParticleVector::Always({0, -9.81f, 0});
};
void Describe(StructBuilder<ForceModule>& type);

struct DragModule
{
	ParticleNumber Drag = ParticleNumber::Always(1);
	ParticleVector Wind;
};
void Describe(StructBuilder<DragModule>& type);

struct NoiseModule
{
	ParticleNumber Strength = ParticleNumber::Always(2);
	float Swirls = 1;
	float Speed = 0.3f;
};
void Describe(StructBuilder<NoiseModule>& type);

struct VortexModule
{
	ParticleNumber Strength = ParticleNumber::Always(5);
	ParticleNumber Pull;
	vec3 Axis{0, 1, 0};
	vec3 Center{0.0f};
};
void Describe(StructBuilder<VortexModule>& type);

struct AttractModule
{
	ParticleNumber Strength = ParticleNumber::Always(5);
	vec3 Center{0.0f};
	float Radius = 0;
	float EndsWithin = 0;
};
void Describe(StructBuilder<AttractModule>& type);

struct SpeedLimitModule
{
	ParticleNumber Speed = ParticleNumber::Always(5);
};
void Describe(StructBuilder<SpeedLimitModule>& type);

struct SizeBySpeedModule
{
	ParticleNumber Factor = ParticleNumber::Always(2);
	float Speed = 10;
};
void Describe(StructBuilder<SizeBySpeedModule>& type);

struct FramesModule
{
	int First = 0;
	int Count = 0;
	bool OverLife = true;
	float Rounds = 1;
	float FramesPerSecond = 12;
};
void Describe(StructBuilder<FramesModule>& type);

enum class ParticleObstacle : uint8_t
{
	Scene,
	Ground,
};
void Describe(EnumBuilder<ParticleObstacle>& type);

enum class ParticleImpact : uint8_t
{
	Bounce,
	Stay,
	End,
};
void Describe(EnumBuilder<ParticleImpact>& type);

struct CollideModule
{
	ParticleObstacle With = ParticleObstacle::Scene;
	float Height = 0;
	float Thickness = 0.5f;
	ParticleImpact Then = ParticleImpact::Bounce;
	ParticleNumber Bounce = ParticleNumber::Always(0.4f);
	ParticleNumber Friction = ParticleNumber::Always(0.2f);
	float Radius = 0.5f;
};
void Describe(StructBuilder<CollideModule>& type);

// Where an input of a module is worked out from, on the card.
struct PackedParticleInput
{
	vec4 A{0.0f}; // The value, or the least of random ones.
	vec4 B{0.0f}; // The most of them.
	// A ParticleValueKind (a parameter has become a constant), where its curve begins, and 1 if one random number is
	// for all of it.
	glm::uvec4 How{0};
};
// As ParticleModuleData in ParticleTypes.hlsli.
struct PackedParticleModule
{
	glm::uvec4 Head{0}; // Its kind, and what tells its random numbers from those of others.
	vec4 P0{0.0f}, P1{0.0f};
	PackedParticleInput Inputs[3];
};

// Knows the parameters of the effect and collects its curves while modules are written.
class ParticleInputs
{
public:
	virtual ~ParticleInputs() = default;
	virtual PackedParticleInput Pack(const ParticleNumber& value) = 0;
	virtual PackedParticleInput Pack(const ParticleVector& value) = 0;
	virtual PackedParticleInput Pack(const ParticleColor& value) = 0;
};

struct ParticleModuleInfo
{
	ParticleModuleKind Kind = ParticleModuleKind::Count;
	const char* Name = "";  // As people read it.
	const char* Group = ""; // In menus.
	const char* Note = "";
	bool IsForStart = false;
	bool IsForUpdate = false;
	const Type* Values = nullptr;
	std::function<void(const void* values, PackedParticleModule& out, ParticleInputs& inputs)> Pack;
};
const ParticleModuleInfo& InfoOf(ParticleModuleKind kind);

// With these values besides those it comes with; what is as it comes is left out.
ParticleModule MakeParticleModule(ParticleModuleKind kind, const Json& values = Json::MakeObject());
template <class T>
ParticleModule MakeParticleModule(ParticleModuleKind kind, const T& values)
{
	return MakeParticleModule(kind, ToJson(TypeOf<T>(), &values));
}
Json WithoutStandards(ParticleModuleKind kind, const void* values);

} // namespace Engine
