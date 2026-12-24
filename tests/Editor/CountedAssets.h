#pragma once
// A cube, its paint and a sound that lie outside of the project and count how often they are read. What is shown all
// the time has to hold what it shows: the database forgets what nobody holds, and reads its file again for whoever asks
// next.
#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Assets/Material.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Audio/Sound.h"

#include <doctest/doctest.h>

namespace Tests
{

class CountedAssets final : public Engine::AssetProvider
{
public:
	int Reads = 0;

	static std::shared_ptr<CountedAssets> AddTo(Engine::AssetDatabase& assets)
	{
		const auto counted = std::make_shared<CountedAssets>();
		counted->m_Cube = **assets.Load<Engine::Mesh>(Engine::BuiltInMesh("Cube"));
		for (Engine::MeshPart& part : counted->m_Cube.Parts)
			part.Material = Paint();
		assets.AddProvider(counted, "Tests");
		REQUIRE(assets.RenewProviders("Tests").IsOk());
		return counted;
	}
	static Engine::AssetId Mesh() { return Engine::ProvidedId("Tests", "Counted", "Mesh", "Cube"); }
	static Engine::AssetId Paint() { return Engine::ProvidedId("Tests", "Counted", "Material", "Paint"); }
	static Engine::AssetId Tone() { return Engine::ProvidedId("Tests", "Counted", "Sound", "Tone"); }

	std::string Name() const override { return "Counted"; }
	Engine::Result<std::vector<Engine::ProvidedAsset>> List() override
	{
		return std::vector<Engine::ProvidedAsset>{{"Cube", "Mesh", "Counted/Cube"},
			{"Paint", "Material", "Counted/Paint"}, {"Tone", "Sound", "Counted/Tone"}};
	}
	Engine::Result<std::shared_ptr<const void>> Read(const Engine::ProvidedAsset& asset) override
	{
		Reads++;
		if (asset.Kind == "Mesh")
			return std::shared_ptr<const void>(std::make_shared<const Engine::Mesh>(m_Cube));
		if (asset.Kind == "Sound")
		{
			const auto sound = std::make_shared<Engine::Sound>();
			sound->Frames = 48000;
			sound->Samples.resize(48000);
			return std::shared_ptr<const void>(sound);
		}
		return std::shared_ptr<const void>(std::make_shared<const Engine::Material>());
	}

private:
	Engine::Mesh m_Cube;
};

} // namespace Tests
