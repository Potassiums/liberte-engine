// Effects made of particles: how agents make them, and how they are made on the page VFX.
#include "Editor/Window/CreateMenu.h"
#include "Editor/WindowFixture.h"
#include "Engine/Particles/EmitterStarters.h"
#include "Engine/Particles/ParticleModules.h"
#include "Engine/Particles/ParticleProgram.h"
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
		Shared().Show(Ui::PanelId::Effects);
		Rest();
		HalveBelowViewport();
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

TEST_CASE_FIXTURE(EffectFixture, "On its page emitters and modules are added, changed, switched off and taken away")
{
	Show();
	CHECK(Has("VFX/effect preview"));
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
	CHECK(Has("VFX/Strength")); // What was just added is chosen, and its values are beside it.

	const std::string head = std::format("emitter 0 Update {}", last);
	Click("##" + head + " on");
	Rest();
	CHECK_FALSE(Now().Emitters[0].Update[last].IsOn);
	Click(head, 1);
	Rest();
	Click("Move Up");
	Rest();
	CHECK_EQ(Now().Emitters[0].Update[last - 1].Kind, ParticleModuleKind::Vortex);
	CHECK(Has("VFX/Strength")); // It is still the one that is chosen.
	Click("##emitter 0 menu");
	Rest();
	Click("Delete");
	Rest();
	REQUIRE_EQ(Now().Emitters.size(), 1);
	CHECK_EQ(Now().Emitters[0].Name, "Smoke");
	for (int i = 0; i < 5; i++)
		Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK_EQ(Now().Emitters.size(), 1);
	CHECK_EQ(Now().Emitters[0].Name, "Fountain");
	CHECK_EQ(Steps(), before);
}

TEST_CASE_FIXTURE(EffectFixture, "Modules and emitters are dragged to other places, and with Alt copied")
{
	Run("Particles.AddEmitter", With(R"({"Effect": $1, "From": "Smoke"})", {Effect}));
	Show();
	const ParticleEffect before = Now();
	const size_t steps = Steps();
	const auto kinds = [&](size_t emitter, bool isStart)
	{
		std::vector<ParticleModuleKind> all;
		const ParticleEmitter one = Now().Emitters[emitter];
		for (const ParticleModule& module : isStart ? one.Start : one.Update)
			all.push_back(module.Kind);
		return all;
	};
	const auto place = [&](const char* item, float share) // How far down in it.
	{
		const ImRect box = Item(item).Place;
		return ImVec2(box.GetCenter().x, box.Min.y + box.GetHeight() * share);
	};

	// The first one behind the second.
	std::vector<ParticleModuleKind> order = kinds(0, true);
	REQUIRE_GE(order.size(), 3);
	Drag(PlaceOf("emitter 0 Start 0"), place("emitter 0 Start 1", 0.8f));
	Rest();
	std::swap(order[0], order[1]);
	CHECK_EQ(kinds(0, true), order);
	CHECK_EQ(Steps(), steps + 1);

	// To another emitter, before its first.
	const std::vector<ParticleModuleKind> there = kinds(1, true);
	Drag(PlaceOf("emitter 0 Start 2"), place("emitter 1 Start 0", 0.2f));
	Rest();
	CHECK_EQ(kinds(0, true).size(), order.size() - 1);
	REQUIRE_EQ(kinds(1, true).size(), there.size() + 1);
	CHECK_EQ(kinds(1, true)[0], order[2]);

	// Life is given once: it cannot be done in every step, so it is not taken there.
	order = kinds(0, true);
	const ptrdiff_t life = std::ranges::find(order, ParticleModuleKind::Life) - order.begin();
	REQUIRE_LT(life, std::ssize(order));
	const ParticleEffect kept = Now();
	Drag(PlaceOf(std::format("emitter 0 Start {}", life)), PlaceOf("emitter 0 Update 0"));
	Rest();
	CHECK_EQ(Now(), kept);

	// The second emitter before the first, and a copy of it behind both.
	Drag(PlaceOf("emitter 1"), {Item("emitter 0").Place.Min.x + 10, PlaceOf("emitter 0").y});
	Rest();
	REQUIRE_EQ(Now().Emitters.size(), 2);
	CHECK_EQ(Now().Emitters[0].Name, "Smoke");
	Interface.MakeCurrent();
	ImGui::GetIO().AddKeyEvent(ImGuiMod_Alt, true);
	Drag(PlaceOf("emitter 0"), {Item("##emitter 1 menu").Place.Max.x, PlaceOf("emitter 1").y});
	ImGui::GetIO().AddKeyEvent(ImGuiMod_Alt, false);
	Rest();
	REQUIRE_EQ(Now().Emitters.size(), 3);
	CHECK_EQ(Now().Emitters[2].Name, "Smoke 2");
	CHECK_EQ(Now().Emitters[2].Start, Now().Emitters[0].Start);

	while (Steps() > steps)
		Run("Edit.Undo");
	CHECK_EQ(Now(), before);
}

TEST_CASE_FIXTURE(EffectFixture, "The keys of the page copy, paste, switch off and take away what is chosen")
{
	Show();
	const ParticleEffect before = Now();
	const size_t steps = Steps();
	Click("emitter 0");
	Press(ImGuiMod_Ctrl | ImGuiKey_D);
	Rest();
	REQUIRE_EQ(Now().Emitters.size(), 2);
	CHECK_EQ(Now().Emitters[1].Name, "Fountain 2");
	CHECK(Editor->Scene().Count() == 0); // It was not about the scene.

	Click("emitter 0 Update 0");
	const ParticleModule module = Now().Emitters[0].Update[0];
	const size_t count = Now().Emitters[1].Update.size();
	Press(ImGuiMod_Ctrl | ImGuiKey_C);
	Click("emitter 1");
	Press(ImGuiMod_Ctrl | ImGuiKey_V);
	Rest();
	REQUIRE_EQ(Now().Emitters[1].Update.size(), count + 1);
	CHECK_EQ(Now().Emitters[1].Update.back(), module);
	Press(ImGuiKey_H);
	Rest();
	CHECK_FALSE(Now().Emitters[1].Update.back().IsOn);
	Press(ImGuiMod_Alt | ImGuiKey_UpArrow);
	Rest();
	CHECK_FALSE(Now().Emitters[1].Update[count - 1].IsOn);
	Press(ImGuiKey_Delete);
	Rest();
	CHECK_EQ(Now().Emitters[1].Update.size(), count);

	// Esc goes from the module to its emitter; the arrows go along the cards.
	Press(ImGuiKey_Escape);
	Press(ImGuiKey_Delete);
	Rest();
	REQUIRE_EQ(Now().Emitters.size(), 1);
	Press(ImGuiKey_DownArrow);
	Press(ImGuiKey_Delete);
	Rest();
	CHECK_EQ(Now().Emitters[0].Start.size(), before.Emitters[0].Start.size() - 1);

	Click("emitter 0");
	Press(ImGuiMod_Ctrl | ImGuiKey_C);
	Press(ImGuiMod_Ctrl | ImGuiKey_V);
	Rest();
	CHECK_EQ(Now().Emitters.size(), 2);
	Clipboard = "something else";
	Press(ImGuiMod_Ctrl | ImGuiKey_V);
	Rest();
	CHECK_EQ(Now().Emitters.size(), 2);
	CHECK_NE(Shared().LastRemark.Text.find("no emitter"), std::string::npos);

	while (Steps() > steps)
		Run("Edit.Undo");
	CHECK_EQ(Now(), before);
}

TEST_CASE_FIXTURE(EffectFixture, "An emitter gets another name where it stands")
{
	Show();
	DoubleClick("emitter 0");
	Rest();
	REQUIRE(Has("##emitter name"));
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("Spray");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_EQ(Now().Emitters[0].Name, "Spray");
	CHECK_FALSE(Has("##emitter name"));
	Press(ImGuiKey_F2);
	Rest();
	REQUIRE(Has("##emitter name"));
	Press(ImGuiKey_Escape);
	Rest();
	CHECK_FALSE(Has("##emitter name"));
	CHECK_EQ(Now().Emitters[0].Name, "Spray");
}

TEST_CASE_FIXTURE(
	EffectFixture, "In the strip of time one looks at a moment, and drags when an emitter begins and ends")
{
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Emitters[0].Loops": false, "Emitters[0].Duration": 2,
		"Emitters[0].Delay": 0.5}})",
						 {Effect}));
	Show();
	const size_t steps = Steps();
	const auto now = [&] { return Now().Emitters[0]; };
	const ImRect bar = Item("bar 0").Place;
	const ParticleSpan span = SpanOf(Now(), {});
	const float perSecond = bar.GetWidth() / static_cast<float>(span.Emission + span.Life), y = bar.GetCenter().y;

	Drag({bar.Min.x + 1.5f * perSecond, y}, {bar.Min.x + 2.5f * perSecond, y});
	Rest();
	CHECK_EQ(now().Delay, doctest::Approx(1.5f).epsilon(0.05));
	CHECK_EQ(now().Duration, 2);
	CHECK_EQ(Steps(), steps + 1);
	Run("Edit.Undo");
	Rest();
	CHECK_EQ(now().Delay, 0.5f);

	Drag({bar.Min.x + 2.5f * perSecond, y}, {bar.Min.x + 1.5f * perSecond, y});
	Rest();
	CHECK_EQ(now().Duration, doctest::Approx(1).epsilon(0.06));
	CHECK_EQ(now().Delay, 0.5f);
	CHECK_EQ(Steps(), steps + 1);

	// Esc takes it back while it is dragged.
	const float before = now().Duration;
	MoveTo({bar.Min.x + 1, y});
	Rest();
	const ParticleSpan shorter = SpanOf(Now(), {});
	const float each = bar.GetWidth() / static_cast<float>(shorter.Emission + shorter.Life);
	MoveTo({bar.Min.x + 1.0f * each, y});
	Button(true);
	MoveTo({bar.Min.x + 1.4f * each, y});
	MoveTo({bar.Min.x + 1.8f * each, y});
	CHECK_GT(now().Delay, 0.6f);
	Press(ImGuiKey_Escape);
	Button(false);
	Rest();
	CHECK_EQ(now().Delay, 0.5f);
	CHECK_EQ(now().Duration, before);

	// A click on the numbers holds it there.
	const ImRect time = Item("time of effect").Place;
	ClickAt({time.GetCenter().x, time.GetCenter().y});
	const auto isHeld = [&] { return Has("##hold effect") && !Shared().IsAwake; };
	Shared().IsAwake = false;
	Step();
	CHECK(isHeld());
	Press(ImGuiKey_Space);
	Shared().IsAwake = false;
	Step();
	CHECK_FALSE(isHeld());
}

TEST_CASE_FIXTURE(EffectFixture, "The page shows what was clicked, until it is pinned, and Details lead to it")
{
	const std::string smoke = Run("Asset.Create", R"({"Path": "Effects/Haze.particles"})").Find("Asset")->AsString();
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Emitters[0].Name": "Haze"}})", {smoke}));
	const auto show = [&](const std::string& effect)
	{
		Shared().SelectedAssets = {*AssetId::Parse(effect)};
		Shared().IsAssetInDetails = true;
		Rest();
	};
	const auto shown = [&] { return Shared().Edited.Assets().Find(*AssetId::Parse(Effect))->Name; };
	CHECK_EQ(shown(), "Fire");

	// Its page is one click away, and there is no second place to change it.
	show(Effect);
	CHECK_FALSE(Has("effect preview"));
	Click("Details/Edit in VFX");
	Rest();
	REQUIRE(Has("VFX/effect preview"));
	CHECK_FALSE(Has("Details/Add Emitter"));
	const auto has = [&](const char* effect) { return Has(std::format("VFX/{}###asset", effect)); };
	CHECK(has("Fire"));
	show(smoke);
	CHECK(has("Haze"));
	Click("##pin effect");
	show(Effect);
	CHECK(has("Haze"));
	Click("##pin effect");
	Rest();
	CHECK(has("Fire"));

	// What plays one shows it too, and what plays none changes nothing.
	Ui::PlaceAsset(Shared(), *AssetId::Parse(smoke), {});
	Rest();
	Shared().Show(Ui::PanelId::Effects);
	Rest();
	CHECK(has("Haze"));
	Run("Entity.Create", R"({"Name": "Lamp"})");
	Rest();
	CHECK(has("Haze"));
	std::filesystem::remove(Editor->ProjectFolder() / "Effects/Haze.particles");
	Run("Asset.Refresh");
	Rest();
	CHECK_FALSE(Has("effect preview"));
	CHECK(Has("New Effect"));
}

TEST_CASE_FIXTURE(EffectFixture, "The page has room for its parts in a window of any width")
{
	Show();
	for (const bool hasSide : {true, false})
	{
		Shared().Settings().Effects.Side = hasSide;
		for (Size.x = 300; Size.x < 1600; Size.x += 20)
			Step();
		CHECK(Has("VFX/emitter 0"));
	}
	// The values go before the picture.
	Shared().Settings().Effects.Side = true;
	Size.x = 960;
	Rest();
	CHECK_FALSE(Has("effect preview"));
	Click("VFX/emitter 0");
	Rest();
	CHECK(Has("VFX/Duration"));
}

TEST_CASE_FIXTURE(EffectFixture, "A new effect goes to the source that has none yet")
{
	const std::string source =
		Run("Entity.Create", R"({"Name": "Torch", "Components": {"Transform": {}, "ParticleSource": {}}})")
			.Find("Entity")
			->AsString();
	Run("Selection.Set", With(R"({"Entities": [$1]})", {source}));
	Shared().Show(Ui::PanelId::Effects);
	Rest();
	CHECK_FALSE(Has("effect preview"));
	Click("VFX/New Effect");
	Rest();
	Click("Smoke");
	Rest();
	CHECK(Has("effect preview"));
	const World& world = Editor->Scene();
	const AssetId made = world.TryGet<ParticleSource>(world.Find(*EntityId::Parse(source)))->Effect;
	REQUIRE(made);
	CHECK_EQ(Editor->Assets().Find(made)->Path, "Effects/Smoke.particles");
	CHECK_EQ((**Editor->Assets().Load<ParticleEffect>(made)).Emitters.at(0).Name, "Smoke");
	CHECK_EQ(Shared().Selected().size(), 1);

	// Put into the scene it plays there as well.
	const size_t count = world.Count();
	Click("Put into Scene");
	Rest();
	CHECK_EQ(world.Count(), count + 1);
}

TEST_CASE_FIXTURE(EffectFixture, "On its page a value is taken from a parameter, whatever that is called later")
{
	Show();
	// Something in the row of this name, wherever that has to be scrolled to.
	const auto item = [&](std::string_view row, std::string_view label) -> const Ui::ItemBook::Item&
	{
		const ImRect panel = ImGui::FindWindowByName(Ui::PanelName("VFX").c_str())->InnerRect;
		const ImVec2 below(panel.Max.x - 60, panel.Max.y - 30);
		const std::string name = std::format("VFX/{}", row);
		Click("emitter 0");
		if (row.starts_with("Parameters")) // They belong to all of the effect.
			Click("crumb 0");
		Rest();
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
