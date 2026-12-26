#include "Buoys.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Core/File.h"
#include "Engine/Interface/InterfaceComponents.h"
#include "Engine/Particles/ParticleSource.h"
#include "Engine/PluginApi/PluginExport.h"
#include "Engine/Reflect/Value.h"
#include "Engine/Render/SpriteComponents.h"
#include "Engine/World/PrefabAsset.h"
#include "Engine/World/Transform.h"

#include <cmath>
#include <format>

namespace Buoys
{

namespace
{

constexpr float s_Circle = 6.2831853f;

Result<void> ReadWave(const std::filesystem::path& path, void* wave)
{
	const Result<Json> json = ReadJsonFile(path);
	return json ? FromJson(TypeOf<Wave>(), wave, *json, "wave") : json.GetError();
}

Result<void> WriteWave(const std::filesystem::path& path, const void* wave)
{
	return WriteJsonFile(path, ToJson(TypeOf<Wave>(), wave));
}

class WaveFile final : public AssetFile
{
public:
	explicit WaveFile(std::filesystem::path path)
		: m_Path(std::move(path))
	{
	}
	Result<std::shared_ptr<const void>> Read(const AssetPart*) override
	{
		const auto wave = std::make_shared<Wave>();
		if (const Result<void> good = ReadWave(m_Path, wave.get()); !good)
			return good.GetError();
		return std::shared_ptr<const void>(wave);
	}

private:
	std::filesystem::path m_Path;
};

// Four cones around a buoy, written as in a file. The versions are those that this was written for, so the engine can
// bring it up to date when its components change.
Prefab MakeRing()
{
	const std::string ring = "00000000000000a0", cone = ProvidedId("example.buoys", "Cones", "Mesh", "4").ToText();
	Prefab prefab;
	prefab.Versions = Json::MakeObject({{"Transform", 1}, {"MeshRenderer", 1}, {"example.buoys/Buoy", 2}});
	prefab.Entities.Append(Json::MakeObject({{"id", ring}, {"name", "Ring"}, {"components", Json::MakeObject()}}));
	const auto add = [&](const char* name, vec3 position, Json components)
	{
		components.Set("Transform", Json::MakeObject({{"Position", ToJson(position)}}));
		prefab.Entities.Append(
			Json::MakeObject({{"id", std::format("{:016x}", 0xa0 + prefab.Entities.AsArray().size())}, {"name", name},
				{"parent", ring}, {"components", std::move(components)}}));
	};
	add("Buoy", vec3(0), Json::MakeObject({{"example.buoys/Buoy", ToJson(Buoy())}}));
	for (int i = 0; i < 4; i++)
	{
		const float angle = s_Circle * static_cast<float>(i) / 4;
		add("Cone", {3 * std::cos(angle), 0, 3 * std::sin(angle)},
			Json::MakeObject({{"MeshRenderer", Json::MakeObject({{"Mesh", cone}})}}));
	}
	return prefab;
}

// Cones with three sides, four sides, ... and some of them as a prefab. None of them is in a file: they are calculated
// when somebody wants one.
class Cones final : public AssetProvider
{
public:
	explicit Cones(std::function<int()> most)
		: m_Most(std::move(most))
	{
	}
	std::string Name() const override { return "Cones"; }
	bool MayExport() const override { return true; }
	Result<std::vector<ProvidedAsset>> List() override
	{
		std::vector<ProvidedAsset> all = {{"Ring", "Prefab", "Cones/Ring"}};
		for (int sides = 3; sides <= m_Most(); sides++)
			all.push_back({std::to_string(sides), "Mesh", std::format("Cones/With {} sides", sides)});
		return all;
	}
	Result<std::shared_ptr<const void>> Read(const ProvidedAsset& asset) override
	{
		if (asset.Kind == Prefab::s_AssetKind)
			return std::shared_ptr<const void>(std::make_shared<Prefab>(MakeRing()));
		const auto mesh = std::make_shared<Mesh>();
		const uint32_t sides = static_cast<uint32_t>(std::stoi(asset.Key));
		mesh->Positions = {{0, 1, 0}, {0, 0, 0}};
		for (uint32_t i = 0; i < sides; i++)
		{
			const float angle = s_Circle * static_cast<float>(i) / static_cast<float>(sides);
			mesh->Positions.emplace_back(0.5f * std::cos(angle), 0, -0.5f * std::sin(angle));
			const uint32_t here = 2 + i, next = 2 + (i + 1) % sides;
			mesh->Indices.insert(mesh->Indices.end(), {0, here, next, 1, next, here});
		}
		mesh->Parts.push_back({.FirstIndex = 0, .IndexCount = sides * 6, .Material = {}, .Box = {}});
		mesh->Complete();
		return std::shared_ptr<const void>(mesh);
	}

private:
	std::function<int()> m_Most;
};

} // namespace

class BuoysPlugin final : public Plugin
{
public:
	Result<void> Register(PluginRegistrar& registrar) override
	{
		if (const Result<void> good = registrar.AddComponent<Buoy>(); !good)
			return good;
		if (const Result<void> good = registrar.AddSettings<ProjectChoices>(SettingsScope::Project); !good)
			return good;
		if (const Result<void> good = registrar.AddSettings<UserChoices>(SettingsScope::User); !good)
			return good;
		if (const Result<void> good = registrar.AddImporter({
				.Kind = Wave::s_AssetKind,
				.Extensions = {".wave"},
				.Open = [](const AssetSource& source) -> Result<std::unique_ptr<AssetFile>>
				{ return std::unique_ptr<AssetFile>(std::make_unique<WaveFile>(source.Path)); },
				.Content = &TypeOf<Wave>(),
				.ReadContent = ReadWave,
				.WriteContent = WriteWave,
			});
			!good)
			return good;
		if (const Result<void> good =
				registrar.AddProvider(std::make_unique<Cones>([this] { return Choices().MostSides; }));
			!good)
			return good;
		if (const Result<void> good = registrar.AddFunction<Lift, Lifted>(
				"Raise", "Lifts a buoy at once, and tells where it is then.", Raise);
			!good)
			return good;
		return registrar.AddSystem(
			{.Name = "Float", .Run = [this](PluginStep& step) { Float(step); }, .After = "Clock"});
	}
	Result<void> Start(PluginHost& host) override
	{
		m_Host = &host;
		host.Log(PluginHost::Level::Info, host.Settings<UserChoices>(SettingsScope::User).Greeting);
		return {};
	}
	void SettingsChanged() override
	{
		m_Host->Log(
			PluginHost::Level::Info, "now it is " + m_Host->Settings<UserChoices>(SettingsScope::User).Greeting);
	}

private:
	static Result<Lifted> Raise(PluginStep& step, const Lift& lift)
	{
		const Entity which = step.World.Find(lift.Which);
		const bool isThere = which != Entity::None;
		const Buoy* buoy = isThere ? step.World.TryGet<Buoy>(which) : nullptr;
		Transform* transform = isThere ? step.World.TryGet<Transform>(which) : nullptr;
		if (!buoy || !transform)
			return Error{"Which has to be an entity with a Buoy and a Transform"};
		transform->Position.y += lift.Height;
		return Lifted{transform->Position, buoy->Height};
	}
	ProjectChoices Choices() const
	{
		return m_Host ? m_Host->Settings<ProjectChoices>(SettingsScope::Project) : ProjectChoices();
	}
	void Float(PluginStep& step)
	{
		if (const auto* second = step.Input.ForPlayer(2); second && second->ValueOf(InputControl::GamepadStart) > 0)
			return; // The second player can hold the buoys still.
		const float usual = Choices().WaveSeconds;
		const float time = static_cast<float>(step.Step) * step.Seconds;
		step.World.Each<Buoy, Transform>(
			[&](Entity, Buoy& buoy, Transform& transform)
			{
				float seconds = usual;
				if (buoy.Wave)
					if (const Result<std::shared_ptr<const Wave>> wave = step.Assets.Load<Wave>(buoy.Wave))
						seconds = (*wave)->Seconds;
				const float before = std::sin(s_Circle * (time - step.Seconds) / seconds);
				transform.Position.y += buoy.Height * (std::sin(s_Circle * time / seconds) - before);
				if (buoy.Splash && !step.Audio.IsPlaying(buoy.Splashing))
					buoy.Splashing = step.Audio.Play({.Sound = buoy.Splash, .At = transform.Position, .Volume = 0.5f});
				step.Audio.Move(buoy.Splashing, transform.Position);
			});
		// What falls onto one that is solid is thrown up again at 4 m/s, unless it would hit its head.
		for (const Touch& touch : step.Physics.Touches())
		{
			Body* body = step.World.TryGet<Body>(touch.Other);
			if (body && touch.Phase == TouchPhase::Begins && step.World.TryGet<Buoy>(touch.Thing) &&
				!step.Physics.CastRay(touch.Position, {0, 1, 0}, 3, {.Except = touch.Other}))
				body->Push({0, 4 * body->Mass, 0});
		}
		// What tears itself off goes on its way at once.
		for (const JointBreak& broken : step.Physics.Breaks())
			if (Body* body = step.World.TryGet<Body>(broken.Joint); body && step.World.TryGet<Buoy>(broken.Joint))
				body->GravityScale = -1;
		// One that is flat turns round with every wave, and one with a map leaves a tile on it for every second.
		step.World.Each<Buoy, SpriteRenderer>([&](Entity, const Buoy&, SpriteRenderer& sprite)
			{ sprite.IsFlippedX = std::cos(s_Circle * time / usual) < 0; });
		step.World.Each<Buoy, TileMap>([&](Entity, const Buoy&, TileMap& map)
			{ map.Put(ivec2(static_cast<int>(time), 0), Tile{.Frame = 3}.Pack()); });
		// One that is a text on the screen counts the waves.
		step.World.Each<Buoy, Label>(
			[&](Entity, const Buoy&, Label& label) { label.Text = std::format("{:.1f} waves", time / usual); });
		// One with an effect sprays the more, the faster the water carries it.
		step.World.Each<Buoy, ParticleSource>([&](Entity, const Buoy&, ParticleSource& spray)
			{ spray.Set("Speed", std::abs(std::cos(s_Circle * time / usual))); });
	}

	PluginHost* m_Host = nullptr;
};

} // namespace Buoys

ENGINE_PLUGIN(Buoys::BuoysPlugin)
