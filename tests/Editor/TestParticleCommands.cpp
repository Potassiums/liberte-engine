// Effects made of particles: how agents make them, and how they are made in Details.
#include "Editor/Window/CreateMenu.h"
#include "Editor/WindowFixture.h"
#include "Engine/Particles/EmitterStarters.h"
#include "Engine/Particles/ParticleModules.h"
#include "Engine/Particles/ParticleSource.h"

#include <doctest/doctest.h>

#include <algorithm>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct EffectFixture : WindowFixture
{
	EffectFixture()
		: WindowFixture(false, {1600, 1400})
	{
		MakeProject();
		Effect = Run("Asset.Create", R"({"Path": "Effects/Fire.particles"})").Find("Asset")->AsString();
	}
	ParticleEffect Now() { return **Editor->Assets().Load<ParticleEffect>(*AssetId::Parse(Effect)); }
	void Show()
	{
		Shared().SelectedAssets = {*AssetId::Parse(Effect)};
		Shared().IsAssetInDetails = true;
		Rest();
	}
	size_t Steps() const { return Editor->GetHistory().Position(); }

	std::string Effect;
};

} // namespace

TEST_SUITE_BEGIN("ParticleCommands");

TEST_CASE_FIXTURE(EffectFixture, "Every kind of module says what it takes and where it stands")
{
	const Json all = Run("Particles.Modules");
	CHECK_EQ(all.Find("Modules")->AsArray().size(), static_cast<size_t>(ParticleModuleKind::Count));
	const Json life = Run("Particles.Modules", R"({"Kind": "Life"})").Find("Modules")->AsArray().at(0);
	CHECK_EQ(WriteJson(*life.Find("In"), JsonStyle::Compact), R"(["Start"])");
	CHECK_NE(WriteJson(*life.Find("Values")).find("\"Seconds\""), std::string::npos);
}

TEST_CASE_FIXTURE(EffectFixture, "An effect is put together by commands, and each is taken back")
{
	REQUIRE_EQ(Now().Emitters.size(), 1);
	const ParticleEffect before = Now();
	CHECK_EQ(
		Run("Particles.AddEmitter", With(R"({"Effect": $1, "From": "Fire"})", {Effect})).Find("Emitter")->AsString(),
		"Fire");
	CHECK_EQ(
		Run("Particles.AddEmitter", With(R"({"Effect": $1, "From": "Fire"})", {Effect})).Find("Emitter")->AsString(),
		"Fire 2");
	CHECK_EQ(Now().Emitters.size(), 3);
	Run("Edit.Undo");
	CHECK_EQ(Now().Emitters.size(), 2);

	const size_t count = Now().Emitters[1].Update.size();
	const Json added =
		Run("Particles.AddModule", With(R"({"Effect": $1, "Emitter": "Fire", "In": "Update", "Kind": "Vortex", "At": 0,
			"Values": {"Strength": {"Value": 9}}})",
									   {Effect}));
	CHECK_EQ(added.Find("Index")->AsInteger(), 0);
	REQUIRE_EQ(Now().Emitters[1].Update.size(), count + 1);
	CHECK_EQ(Now().Emitters[1].Update[0].Kind, ParticleModuleKind::Vortex);

	Run("Particles.SetModule", With(R"({"Effect": $1, "Emitter": "Fire", "In": "Update", "Index": 0,
		"Values": {"Pull.Kind": "Random", "Pull.Value": 1, "Pull.Most": 2, "Strength.Value": 5}})",
								   {Effect}));
	// 5 is how it comes, so nothing is written about it.
	CHECK_EQ(WriteJson(Now().Emitters[1].Update[0].Values, JsonStyle::Compact),
		R"({"Pull":{"Kind":"Random","Value":1,"Most":2}})");
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Emitters[1].Rate.Value": 50, "ShownAt": 3}})", {Effect}));
	CHECK_EQ(Now().Emitters[1].Rate.Value, 50);
	for (int i = 0; i < 4; i++)
		Run("Edit.Undo");
	CHECK_EQ(Now(), before);
}

TEST_CASE_FIXTURE(EffectFixture, "What makes no sense is refused, with what would")
{
	const auto fails = [&](const char* command, const char* arguments, std::string_view with)
	{
		const std::string message = FailureOf(command, With(arguments, {Effect}));
		CHECK_MESSAGE(message.find(with) != std::string::npos, message);
	};
	const ParticleEffect before = Now();
	fails("Particles.AddModule", R"({"Effect": $1, "Emitter": "Fountan", "In": "Update", "Kind": "Drag"})",
		"Did you mean 'Fountain'?");
	fails("Particles.AddModule", R"({"Effect": $1, "Emitter": "Fountain", "In": "Start", "Kind": "Drag"})",
		"that belongs into Update");
	fails("Particles.AddModule", R"({"Effect": $1, "Emitter": "Fountain", "In": "Update", "Kind": "Drag", "At": 99})",
		"at most");
	fails("Particles.SetModule", R"({"Effect": $1, "Emitter": "Fountain", "In": "Start", "Index": 40, "Values": {}})",
		"there is no module 40");
	fails("Particles.SetModule",
		R"({"Effect": $1, "Emitter": "Fountain", "In": "Start", "Index": 0, "Values": {"Secnds.Value": 1}})",
		"Seconds");
	fails("Particles.SetModule", R"({"Effect": $1, "Emitter": "Fountain", "In": "Start", "Index": 0,
			"Values": {"Seconds.Kind": "Parameter", "Seconds.Parameter": "Heat"}})",
		"the parameter 'Heat', which the effect does not have");
	CHECK_EQ(Now(), before);
}

TEST_CASE_FIXTURE(EffectFixture, "In Details emitters and modules are added, changed, switched off and taken away")
{
	Show();
	CHECK(Has("Details/effect preview"));
	REQUIRE(Has("emitter 0"));
	const size_t before = Steps();

	Click("Add Emitter");
	Rest();
	Click("Smoke");
	Rest();
	REQUIRE_EQ(Now().Emitters.size(), 2);
	CHECK_EQ(Now().Emitters[1].Name, "Smoke");

	Click("##add emitter 0 Update");
	Rest();
	Click("Vortex");
	Rest();
	const size_t last = Now().Emitters[0].Update.size() - 1;
	REQUIRE_EQ(Now().Emitters[0].Update[last].Kind, ParticleModuleKind::Vortex);
	CHECK_EQ(Steps(), before + 2);

	const std::string head = std::format("emitter 0 Update {}", last);
	Click("##" + head + " on");
	Rest();
	CHECK_FALSE(Now().Emitters[0].Update[last].IsOn);
	Click("##" + head + " menu");
	Rest();
	Click("Move Up");
	Rest();
	CHECK_EQ(Now().Emitters[0].Update[last - 1].Kind, ParticleModuleKind::Vortex);
	Wheel(PlaceOf("##" + head + " menu"), 100);
	Click("##emitter 0 menu");
	Rest();
	Click("Remove");
	Rest();
	REQUIRE_EQ(Now().Emitters.size(), 1);
	CHECK_EQ(Now().Emitters[0].Name, "Smoke");
	for (int i = 0; i < 5; i++)
		Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK_EQ(Now().Emitters.size(), 1);
	CHECK_EQ(Now().Emitters[0].Name, "Fountain");
	CHECK_EQ(Steps(), before);
}

TEST_CASE_FIXTURE(EffectFixture, "In Details a value is taken from a parameter, whatever that is called later")
{
	Show();
	// Something in the row of this name, wherever that has to be scrolled to.
	const auto item = [&](std::string_view row, std::string_view label) -> const Ui::ItemBook::Item&
	{
		const ImRect panel = ImGui::FindWindowByName(Ui::PanelName("Details").c_str())->InnerRect;
		const ImVec2 below(panel.GetCenter().x, panel.Max.y - 30);
		const std::string name = std::format("Details/{}", row);
		if (!Has(name))
			Wheel(below, 100);
		for (int i = 0; i < 50 && !Has(name); i++)
			Wheel(below, -2);
		MoveTo(PlaceOf(name)); // Some of it is only there below the mouse.
		const float y = PlaceOf(name).y;
		const auto found = std::ranges::find_if(Book.Items(), [&](const Ui::ItemBook::Item& each)
			{ return each.Label == label && each.Place.Min.y < y && each.Place.Max.y > y; });
		REQUIRE_MESSAGE(found != Book.Items().end(), "There is no ", std::string(label), " but ", Book.ListOf());
		return *found;
	};
	const auto press = [&](std::string_view row, std::string_view label)
	{
		ClickAt(item(row, label).Place.GetCenter());
		Rest();
	};
	const auto names = [&]
	{
		std::string all;
		for (const ParticleParameter& each : Now().Parameters)
			all += (all.empty() ? "" : ", ") + each.Name;
		return all;
	};

	// With none there nothing is wrong yet, and each new one has a name of its own.
	press("Rate", "##way");
	Click("Parameter");
	Rest();
	CHECK_EQ(Now().Emitters[0].Rate.Kind, ParticleValueKind::Parameter);
	CHECK_EQ(Now().Emitters[0].Rate.Parameter, "");
	press("Parameters", "##add");
	press("Parameters", "##add");
	press("Parameters", "##add");
	CHECK_EQ(names(), "Parameter, Parameter 2, Parameter 3");
	ClickAt(item("Parameters[0]", "Parameters[0]").Place.GetCenter(), 1);
	Rest();
	Click("Duplicate");
	Rest();
	CHECK_EQ(names(), "Parameter, Parameter 4, Parameter 2, Parameter 3");
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	CHECK_EQ(names(), "Parameter, Parameter 2, Parameter 3");

	press("Rate", "##parameter");
	Click("Parameter 2");
	Rest();
	CHECK_EQ(Now().Emitters[0].Rate.Parameter, "Parameter 2");
	press("Parameters[1].Name", "##value");
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("Heat");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_EQ(names(), "Parameter, Heat, Parameter 3");
	CHECK_EQ(Now().Emitters[0].Rate.Parameter, "Heat");

	// One that is needed stays there.
	const ParticleEffect before = Now();
	press("Parameters[1]", "##take out");
	CHECK_EQ(Now(), before);
	press("Parameters[0]", "##take out");
	CHECK_EQ(names(), "Heat, Parameter 3");
	press("Rate", "##way");
	Click("Constant");
	Rest();
	press("Parameters[0]", "##take out");
	CHECK_EQ(names(), "Parameter 3");
	// The one it had is gone, so it takes one that is there.
	press("Rate", "##way");
	Click("Parameter");
	Rest();
	CHECK_EQ(Now().Emitters[0].Rate.Parameter, "Parameter 3");
}

TEST_CASE_FIXTURE(EffectFixture, "An effect that is put into the scene has a row for each of its parameters")
{
	Run("Asset.Set", With(
						 R"({"Asset": $1, "Values": {"Parameters": [{"Name": "Rate", "Number": 40},
				{"Name": "Tint", "Kind": "Color", "Color": [1, 0, 0, 1]}, {"Name": "Wind", "Kind": "Vector"}]}})",
						 {Effect}));
	Ui::PlaceAsset(Shared(), *AssetId::Parse(Effect), {.Position = {1, 0, 2}});
	Rest();
	const std::vector<EntityId> selected = Shared().Selected();
	REQUIRE_EQ(selected.size(), 1);
	const auto source = [&]() -> const ParticleSource&
	{ return *Editor->Scene().TryGet<ParticleSource>(Editor->Scene().Find(selected[0])); };
	CHECK_EQ(source().Effect.ToText(), Effect);
	REQUIRE(Has("effect parameters"));
	for (const char* name : {"Rate", "Tint", "Wind"})
		CHECK(Has(std::string("Details/") + name));

	// A value in the row of its name.
	const ImVec2 row = PlaceOf("Details/Rate");
	const ImRect panel = ImGui::FindWindowByName(Ui::PanelName("Details").c_str())->InnerRect;
	ClickAt({panel.Max.x - 60, row.y});
	ClickAt({panel.Max.x - 60, row.y});
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("70");
	Press(ImGuiKey_Enter);
	Rest();
	REQUIRE_EQ(source().Parameters.size(), 1);
	CHECK_EQ(source().Parameters[0], ParticleParameterValue{"Rate", 70});
}

TEST_CASE_FIXTURE(EffectFixture, "A source that is hidden in the editor shows no particles")
{
	Ui::PlaceAsset(Shared(), *AssetId::Parse(Effect), {});
	RenderScene scene;
	Editor->GatherShown(scene);
	REQUIRE_EQ(scene.Particles.size(), 1);
	Editor->Hide(Shared().Selected().at(0), true);
	Editor->GatherShown(scene);
	CHECK(scene.Particles.empty());
}

TEST_SUITE_END();
