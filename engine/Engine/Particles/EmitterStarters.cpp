#include "Engine/Particles/EmitterStarters.h"

#include "Engine/Assets/BuiltIn.h"
#include "Engine/Particles/ParticleModules.h"

namespace Engine
{

void Describe(EnumBuilder<EmitterStart>& type)
{
	type.Name("EmitterStart");
	type.Value("Fountain", EmitterStart::Fountain, "Drops that are thrown up and fall");
	type.Value("Fire", EmitterStart::Fire, "Flames that rise and glow");
	type.Value("Smoke", EmitterStart::Smoke, "Soft clouds that rise, spread and fade");
	type.Value("Sparks", EmitterStart::Sparks, "Glowing streaks that bounce");
	type.Value("Explosion", EmitterStart::Explosion, "One burst to all sides, over at once");
	type.Value("Dust", EmitterStart::Dust, "Specks that hang in the air");
	type.Value("Shards", EmitterStart::Shards, "One burst of small bodies that tumble and fall");
	type.Value("Empty", EmitterStart::Empty, "Particles that stay where they begin");
}

ParticleEmitter MakeEmitter(EmitterStart start)
{
	using K = ParticleModuleKind;
	using N = ParticleNumber;
	using V = ParticleVector;
	using C = ParticleColor;
	const auto fades = [](std::vector<ParticleColorKey> keys)
	{ return MakeParticleModule(K::Color, ColorModule{C::Along(std::move(keys))}); };
	const auto grows = [](std::vector<ParticleNumberKey> keys)
	{ return MakeParticleModule(K::Size, SizeModule{N::Along(std::move(keys))}); };
	const auto glow = [](float red, float green, float blue) { return C::Always({red, green, blue, 1}); };

	ParticleEmitter out;
	out.Name = TypeOf<EmitterStart>().Values[static_cast<size_t>(start)].Name;
	switch (start)
	{
	case EmitterStart::Fountain:
		out.Rate = N::Always(150);
		out.Start = {MakeParticleModule(K::Life, LifeModule{N::Between(1.2f, 1.8f)}),
			MakeParticleModule(K::Shape, ShapeModule{.Radius = 0.05f}),
			MakeParticleModule(K::Cone, ConeModule{.Speed = N::Between(5, 6.5f), .Angle = 12}),
			MakeParticleModule(K::Size, SizeModule{N::Between(0.04f, 0.09f)}),
			MakeParticleModule(K::Color, ColorModule{C::Between({0.25f, 0.55f, 1, 0.9f}, {0.7f, 0.9f, 1, 0.9f})})};
		out.Update = {MakeParticleModule(K::Force), fades({{0.7f, vec4(1)}, {1, vec4(1, 1, 1, 0)}})};
		break;
	case EmitterStart::Fire:
		out.Rate = N::Always(70);
		out.Start = {MakeParticleModule(K::Life, LifeModule{N::Between(0.6f, 1.1f)}),
			MakeParticleModule(K::Shape, ShapeModule{.Shape = ParticleShape::Cylinder, .Radius = 0.28f, .Height = 0}),
			MakeParticleModule(K::Velocity, VelocityModule{V::Between({-0.15f, 0.9f, -0.15f}, {0.15f, 1.9f, 0.15f})}),
			MakeParticleModule(K::Size, SizeModule{N::Between(0.4f, 0.7f)}), MakeParticleModule(K::Turn)};
		out.Update = {MakeParticleModule(K::Force, ForceModule{V::Always({0, 1.2f, 0})}),
			MakeParticleModule(K::Noise, NoiseModule{.Strength = N::Always(1.2f), .Swirls = 0.7f, .Speed = 0.5f}),
			grows({{0, 0.6f}, {0.25f, 1}, {1, 0.25f}}),
			fades({{0, {3, 1.1f, 0.25f, 0}}, {0.12f, {3, 1.1f, 0.25f, 0.3f}}, {0.55f, {1.8f, 0.35f, 0.04f, 0.2f}},
				{1, {0.5f, 0.04f, 0, 0}}})};
		out.Look = {.Blend = ParticleBlend::Added, .SoftDistance = 0.2f};
		break;
	case EmitterStart::Smoke:
		out.Rate = N::Always(24);
		out.Start = {MakeParticleModule(K::Life, LifeModule{N::Between(2.5f, 4)}),
			MakeParticleModule(K::Shape, ShapeModule{.Radius = 0.15f}),
			MakeParticleModule(K::Velocity, VelocityModule{V::Between({-0.1f, 0.6f, -0.1f}, {0.1f, 1, 0.1f})}),
			MakeParticleModule(K::Size, SizeModule{N::Between(0.4f, 0.7f)}), MakeParticleModule(K::Turn),
			MakeParticleModule(K::Spin, SpinModule{N::Between(-25, 25)}),
			MakeParticleModule(K::Color, ColorModule{C::Between(vec4(vec3(0.35f), 0.6f), vec4(vec3(0.6f), 0.6f))})};
		out.Update = {MakeParticleModule(K::Drag, DragModule{N::Always(0.4f), V::Always({0.4f, 0.8f, 0})}),
			MakeParticleModule(K::Noise, NoiseModule{.Strength = N::Always(0.8f), .Swirls = 1.2f}),
			grows({{0, 0.5f}, {1, 2.4f}}), fades({{0, vec4(1, 1, 1, 0)}, {0.15f, vec4(1)}, {1, vec4(1, 1, 1, 0)}})};
		out.Look = {.IsLit = true, .SoftDistance = 0.4f};
		break;
	case EmitterStart::Sparks:
		out.Rate = N::Always(60);
		out.Start = {MakeParticleModule(K::Life, LifeModule{N::Between(0.5f, 1.4f)}),
			MakeParticleModule(K::Cone, ConeModule{.Speed = N::Between(2, 6), .Angle = 55}),
			MakeParticleModule(K::Size, SizeModule{N::Between(0.02f, 0.04f)}),
			MakeParticleModule(K::Color, ColorModule{glow(12, 5, 1.2f)})};
		out.Update = {MakeParticleModule(K::Force), MakeParticleModule(K::Drag, DragModule{N::Always(0.4f), {}}),
			fades({{0.4f, vec4(1)}, {1, vec4(0.5f, 0.1f, 0.02f, 0)}}), MakeParticleModule(K::Collide)};
		out.Look = {.Blend = ParticleBlend::Added, .Facing = ParticleFacing::Velocity, .Stretch = 0.03f};
		break;
	case EmitterStart::Explosion:
		out.Loops = false;
		out.Rate = N::Always(0);
		out.Bursts = {{.Count = 160}};
		out.Start = {MakeParticleModule(K::Life, LifeModule{N::Between(0.4f, 0.9f)}),
			MakeParticleModule(K::Shape, ShapeModule{.Radius = 0.2f}),
			MakeParticleModule(K::Outward, OutwardModule{N::Between(3, 11)}),
			MakeParticleModule(K::Size, SizeModule{N::Between(0.4f, 0.9f)}), MakeParticleModule(K::Turn)};
		out.Update = {MakeParticleModule(K::Drag, DragModule{N::Always(4), V::Always({0, 0.6f, 0})}),
			grows({{0, 0.4f}, {0.3f, 1}, {1, 1.3f}}),
			fades({{0, {5, 2.4f, 0.8f, 0.5f}}, {0.25f, {2.4f, 0.6f, 0.08f, 0.25f}}, {1, {0.3f, 0.02f, 0, 0}}})};
		out.Look = {.Blend = ParticleBlend::Added, .SoftDistance = 0.3f};
		break;
	case EmitterStart::Dust:
		out.Rate = N::Always(25);
		out.Start = {MakeParticleModule(K::Life, LifeModule{N::Between(4, 7)}),
			MakeParticleModule(K::Shape, ShapeModule{.Shape = ParticleShape::Box, .Size = {6, 3, 6}}),
			MakeParticleModule(K::Size, SizeModule{N::Between(0.008f, 0.02f)}),
			MakeParticleModule(K::Color, ColorModule{C::Always({1, 0.95f, 0.85f, 0.6f})})};
		out.Update = {MakeParticleModule(K::Drag, DragModule{N::Always(1), {}}),
			MakeParticleModule(K::Noise, NoiseModule{.Strength = N::Always(0.15f), .Swirls = 1.5f, .Speed = 0.1f}),
			fades({{0, vec4(1, 1, 1, 0)}, {0.2f, vec4(1)}, {0.8f, vec4(1)}, {1, vec4(1, 1, 1, 0)}})};
		out.Look = {.Blend = ParticleBlend::Added};
		break;
	case EmitterStart::Shards:
		out.Loops = false;
		out.Rate = N::Always(0);
		out.Bursts = {{.Count = 40}};
		out.Start = {MakeParticleModule(K::Life, LifeModule{N::Between(1.5f, 2.5f)}),
			MakeParticleModule(K::Shape, ShapeModule{.Radius = 0.2f}),
			MakeParticleModule(K::Cone, ConeModule{.Speed = N::Between(2, 6), .Angle = 70}),
			MakeParticleModule(K::Size, SizeModule{N::Between(0.05f, 0.14f)}), MakeParticleModule(K::Turn),
			MakeParticleModule(K::Spin, SpinModule{N::Between(-500, 500)})};
		out.Update = {MakeParticleModule(K::Force), grows({{0.8f, 1}, {1, 0}}), MakeParticleModule(K::Collide)};
		out.Look = {.Kind = ParticleDrawKind::Mesh, .Mesh = BuiltInMesh("Cube")};
		break;
	case EmitterStart::Empty:
	case EmitterStart::Count:
		out.Start = {MakeParticleModule(K::Life), MakeParticleModule(K::Size)};
		break;
	}
	return out;
}

} // namespace Engine
