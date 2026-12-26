#pragma once
// What an effect made of particles is: emitters, each with when its particles begin, what is done to them then and in
// every step, and what they look like. The graphics card moves them. docs/PARTICLES.md tells how all of it works.
#include "Engine/Assets/Asset.h"
#include "Engine/Core/Json.h"
#include "Engine/Math/Math.h"
#include "Engine/Reflect/Type.h"

#include <optional>

namespace Engine
{

// --- values ---

enum class ParticleValueKind : uint8_t
{
	Constant,
	Random,
	Curve,
	Parameter,
};
void Describe(EnumBuilder<ParticleValueKind>& type);

struct ParticleNumberKey
{
	float At = 0;
	float Value = 0;
	bool operator==(const ParticleNumberKey&) const = default;
};
void Describe(StructBuilder<ParticleNumberKey>& type);

struct ParticleVectorKey
{
	float At = 0;
	vec3 Value{0.0f};
	bool operator==(const ParticleVectorKey&) const = default;
};
void Describe(StructBuilder<ParticleVectorKey>& type);

struct ParticleColorKey
{
	float At = 0;
	vec4 Value{1.0f};
	bool operator==(const ParticleColorKey&) const = default;
};
void Describe(StructBuilder<ParticleColorKey>& type);

// A value of a module. The three of them differ only in what they are made of.
struct ParticleNumber
{
	ParticleValueKind Kind = ParticleValueKind::Constant;
	float Value = 0;
	float Most = 0;
	std::vector<ParticleNumberKey> Keys;
	std::string Parameter;

	static ParticleNumber Always(float value) { return {.Value = value}; }
	static ParticleNumber Between(float least, float most)
	{
		return {.Kind = ParticleValueKind::Random, .Value = least, .Most = most};
	}
	static ParticleNumber Along(std::vector<ParticleNumberKey> keys)
	{
		return {.Kind = ParticleValueKind::Curve, .Keys = std::move(keys)};
	}
	bool operator==(const ParticleNumber&) const = default;
};
void Describe(StructBuilder<ParticleNumber>& type);

struct ParticleVector
{
	ParticleValueKind Kind = ParticleValueKind::Constant;
	vec3 Value{0.0f};
	vec3 Most{0.0f};
	std::vector<ParticleVectorKey> Keys;
	std::string Parameter;

	static ParticleVector Always(vec3 value) { return {.Value = value}; }
	static ParticleVector Between(vec3 least, vec3 most)
	{
		return {.Kind = ParticleValueKind::Random, .Value = least, .Most = most};
	}
	bool operator==(const ParticleVector&) const = default;
};
void Describe(StructBuilder<ParticleVector>& type);

struct ParticleColor
{
	ParticleValueKind Kind = ParticleValueKind::Constant;
	vec4 Value{1.0f};
	vec4 Most{1.0f};
	std::vector<ParticleColorKey> Keys;
	std::string Parameter;

	static ParticleColor Always(vec4 value) { return {.Value = value}; }
	static ParticleColor Between(vec4 least, vec4 most)
	{
		return {.Kind = ParticleValueKind::Random, .Value = least, .Most = most};
	}
	static ParticleColor Along(std::vector<ParticleColorKey> keys)
	{
		return {.Kind = ParticleValueKind::Curve, .Keys = std::move(keys)};
	}
	bool operator==(const ParticleColor&) const = default;
};
void Describe(StructBuilder<ParticleColor>& type);

enum class ParticleParameterKind : uint8_t
{
	Number,
	Vector,
	Color,
};
void Describe(EnumBuilder<ParticleParameterKind>& type);

// What whoever uses the effect can change about it.
struct ParticleParameter
{
	std::string Name; // Once in an effect, whatever the case.
	ParticleParameterKind Kind = ParticleParameterKind::Number;
	float Number = 0;
	vec3 Vector{0.0f};
	vec4 Color{1.0f};
	vec4 Start() const
	{
		return Kind == ParticleParameterKind::Number   ? vec4(Number)
			   : Kind == ParticleParameterKind::Vector ? vec4(Vector, 0)
													   : Color;
	}
	bool operator==(const ParticleParameter&) const = default;
};
void Describe(StructBuilder<ParticleParameter>& type);

// --- modules ---

// What is in Values is said by ParticleModules.h.
enum class ParticleModuleKind : uint8_t
{
	Life,
	Shape,
	Velocity,
	Cone,
	Outward,
	Inherit,
	Size,
	Color,
	Turn,
	Spin,
	Frame,
	Force,
	Drag,
	Noise,
	Vortex,
	Attract,
	SpeedLimit,
	SizeBySpeed,
	Frames,
	Collide,
	Count
};
void Describe(EnumBuilder<ParticleModuleKind>& type);

struct ParticleModule
{
	ParticleModuleKind Kind = ParticleModuleKind::Life;
	bool IsOn = true;
	Json Values = Json::MakeObject(); // Only what is not as it comes.
	bool operator==(const ParticleModule&) const = default;
};
void Describe(StructBuilder<ParticleModule>& type);

// --- what they look like ---

enum class ParticleDrawKind : uint8_t
{
	Sprite,
	Mesh,
};
void Describe(EnumBuilder<ParticleDrawKind>& type);

enum class ParticleBlend : uint8_t
{
	Mixed,
	Added,
};
void Describe(EnumBuilder<ParticleBlend>& type);

enum class ParticleFacing : uint8_t
{
	Camera,
	Velocity,
	Ground,
};
void Describe(EnumBuilder<ParticleFacing>& type);

struct ParticleLook
{
	ParticleDrawKind Kind = ParticleDrawKind::Sprite;

	AssetId Texture;
	ParticleBlend Blend = ParticleBlend::Mixed;
	bool IsLit = false;
	ParticleFacing Facing = ParticleFacing::Camera;
	vec2 Proportions{1.0f};
	float Stretch = 0;
	float SoftDistance = 0;
	bool IsSorted = true;
	bool BlendsFrames = false;

	AssetId Mesh;
	AssetId Material;
	bool CastsShadows = true;
	bool LooksAhead = false;
	bool operator==(const ParticleLook&) const = default;
};
void Describe(StructBuilder<ParticleLook>& type);

// --- the whole ---

struct ParticleBurst
{
	float At = 0;
	int Count = 20;
	int Times = 1;
	float Every = 0.1f;
	bool operator==(const ParticleBurst&) const = default;
};
void Describe(StructBuilder<ParticleBurst>& type);

struct ParticleEmitter
{
	static constexpr int s_MostParticles = 1 << 20;
	static constexpr size_t s_MostModules = 32; // At the start and in each step.

	std::string Name = "Emitter";
	bool IsOn = true;
	bool MovesAlong = false;
	float Delay = 0;
	float Duration = 1;
	bool Loops = true;
	ParticleNumber Rate = ParticleNumber::Always(20);
	float RatePerMetre = 0;
	std::vector<ParticleBurst> Bursts;
	int MostParticles = 0;
	std::vector<ParticleModule> Start;
	std::vector<ParticleModule> Update;
	ParticleLook Look;
	bool operator==(const ParticleEmitter&) const = default;
};
void Describe(StructBuilder<ParticleEmitter>& type);

struct ParticleEffect
{
	static constexpr const char* s_AssetKind = "ParticleEffect";
	static constexpr size_t s_MostEmitters = 32;

	std::vector<ParticleEmitter> Emitters;
	std::vector<ParticleParameter> Parameters;
	float ShownAt = 1;
	float Reach = 0;

	const ParticleParameter* FindParameter(std::string_view name) const; // Whatever the case.
	// The names of those that such a value can be taken from: a ParticleNumber, a ParticleVector or a ParticleColor.
	std::vector<std::string> ParametersFor(const Type& value) const;
	void RenameParameter(size_t index, const std::string& name); // Also where values are taken from it.
	std::string FreeEmitterName(const std::string& wish) const;
	bool operator==(const ParticleEffect&) const = default;
};
void Describe(StructBuilder<ParticleEffect>& type);

// What makes no sense in it: values that a module does not have, one in the wrong place, two of one name, a value taken
// from a parameter that is not there.
Result<void> CheckParticleEffect(const ParticleEffect& effect);

AssetImporter MakeParticleEffectImporter(); // .particles

} // namespace Engine
