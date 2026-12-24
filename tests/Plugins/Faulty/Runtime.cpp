// Has one of everything that the program calls, and each of them can throw.
#include "Engine/PluginApi/PluginExport.h"
#include "Fault.h"

namespace Faulty
{

using namespace Engine;

struct Part
{
	int Number = 0;
};
static void Describe(StructBuilder<Part>& type)
{
	type.Name("Part").Version(2).Field("Number", &Part::Number);
	type.Upgrade(1, [](Json&) { ThrowIn("Upgrade"); });
	type.Check(
		[](const Part&) -> Result<void>
		{
			ThrowIn("Check");
			return {};
		});
}

struct Thing
{
	static constexpr const char* s_AssetKind = "example.faulty/Thing";
};

class ThingFile final : public AssetFile
{
public:
	std::vector<AssetPart> Parts() const override
	{
		ThrowIn("Parts");
		return {};
	}
	Result<std::shared_ptr<const void>> Read(const AssetPart*) override
	{
		ThrowIn("ReadFile");
		return std::shared_ptr<const void>(std::make_shared<Thing>());
	}
};

class Things final : public AssetProvider
{
public:
	std::string Name() const override
	{
		ThrowIn("ProviderName");
		return "Things";
	}
	Result<std::vector<ProvidedAsset>> List() override
	{
		ThrowIn("List");
		return std::vector<ProvidedAsset>{{"one", Thing::s_AssetKind, "One"}};
	}
	Result<std::shared_ptr<const void>> Read(const ProvidedAsset&) override
	{
		ThrowIn("ReadProvided");
		return std::shared_ptr<const void>(std::make_shared<Thing>());
	}
};

class FaultyPlugin final : public Plugin
{
public:
	FaultyPlugin() { ThrowIn("Constructor"); }
	Result<void> Register(PluginRegistrar& registrar) override
	{
		if (const Result<void> good = registrar.AddComponent<Part>(); !good)
			return good;
		if (const Result<void> good = registrar.AddSettings<Part>(SettingsScope::User); !good)
			return good;
		if (const Result<void> good = registrar.AddSystem({"Fail", [](PluginStep&) { ThrowIn("System"); }}); !good)
			return good;
		if (const Result<void> good = registrar.AddProvider(std::make_unique<Things>()); !good)
			return good;
		if (const Result<void> good = registrar.AddFunction<void, void>("Fail", "Throws.",
				[](PluginStep&) -> Result<void>
				{
					ThrowIn("Function");
					return {};
				});
			!good)
			return good;
		// After all the others, which then have to be taken out again.
		ThrowIn("Register");
		return registrar.AddImporter({
			.Kind = Thing::s_AssetKind,
			.Extensions = {".thing"},
			.Open = [](const AssetSource&) -> Result<std::unique_ptr<AssetFile>>
			{
				ThrowIn("Open");
				return std::unique_ptr<AssetFile>(std::make_unique<ThingFile>());
			},
			.ListCompanions = [](const std::filesystem::path&) -> Result<std::vector<std::string>>
			{
				ThrowIn("ListCompanions");
				return std::vector<std::string>();
			},
		});
	}
	Result<void> Start(PluginHost&) override
	{
		ThrowIn("Start");
		return {};
	}
	void SettingsChanged() override { ThrowIn("SettingsChanged"); }
	void Stop() override { ThrowIn("Stop"); }
};

} // namespace Faulty

ENGINE_PLUGIN(Faulty::FaultyPlugin)
