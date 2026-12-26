// The panel Lighting, and the sun that is grabbed in the viewport.
#include "Editor/View/SunHandle.h"
#include "Editor/WindowFixture.h"
#include "Engine/Render/Components.h"
#include "Engine/Sky/Heavens.h"

TEST_SUITE_BEGIN("Lighting");

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct LightFixture : WindowFixture
{
	LightFixture() { MakeProject(); }
	std::string Put(const char* components, const char* name = "Heaven")
	{
		const std::string id = Run("Entity.Create",
			std::string(R"({"Name": ")") + name + R"(", "Parent": null, "Components": )" + components + "}")
								   .Find("Entity")
								   ->AsString();
		Run("Selection.Set", R"({"Entities": [")" + id + R"("]})");
		Rest();
		return id;
	}
	const World& Scene() { return Editor->Scene(); }
	template <class T>
	const T& The()
	{
		for (const World::OutlineEntry& entry : Scene().Outline())
			if (const T* found = Scene().TryGet<T>(entry.At))
				return *found;
		throw std::runtime_error("there is none");
	}
	void ShowPanel()
	{
		ClickTab("Lighting");
		Rest();
	}
	void TypeInto(std::string_view field, const char* text)
	{
		DoubleClick(field);
		Press(ImGuiMod_Ctrl | ImGuiKey_A);
		Type(text);
		Press(ImGuiKey_Enter);
		Rest();
	}
	size_t Steps() { return Editor->GetHistory().Steps().size(); }
	void LookFromTheSouth()
	{
		Run("View.Set", R"({"From": [0, 3, 10], "At": [0, 3, 0]})");
		Rest();
	}
};

} // namespace

TEST_CASE_FIXTURE(LightFixture, "The lighting begins with the few settings that matter most")
{
	Put(R"({"Atmosphere": {}, "PostEffects": {}})");
	ShowPanel();
	CHECK_FALSE(Shared().Settings().AllLighting);
	CHECK(Has("Lighting/###Time of Day"));
	CHECK(Has("Lighting/###Clouds"));
	Wheel(PlaceOf("Lighting/###Clouds"), -20);
	CHECK(Has("Lighting/###Exposure"));
	CHECK(Has("Lighting/###Glow"));
	Wheel(PlaceOf("Lighting/###Clouds"), 20);
	CHECK_FALSE(Has("Lighting/##search lighting"));

	const size_t before = Steps();
	TypeInto("Lighting/###Time of Day", "18.5");
	CHECK(The<Atmosphere>().Time == 18.5);
	CHECK(Steps() == before + 1);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK(The<Atmosphere>().Time == 10);

	Click("Lighting/Advanced");
	Rest();
	CHECK(Shared().Settings().AllLighting);
	CHECK(Has("Lighting/##search lighting"));
	CHECK_FALSE(Has("Lighting/###Time of Day"));
	Click("Lighting/Simple");
	Rest();
	CHECK(Has("Lighting/###Time of Day"));
}

TEST_CASE_FIXTURE(LightFixture, "A click on a moon makes it that one, and it stays where it is")
{
	Put(R"({"Atmosphere": {}})");
	ShowPanel();
	const vec3 there = HeavensOf(The<Atmosphere>()).ToMoon;
	const size_t before = Steps();
	Click("Lighting/moon 4");
	Rest();
	CHECK_FALSE(The<Atmosphere>().MoonFollowsDate);
	CHECK(The<Atmosphere>().MoonPhase == 0.5f);
	CHECK(HeavensOf(The<Atmosphere>()).MoonLit == doctest::Approx(1));
	CHECK(glm::distance(HeavensOf(The<Atmosphere>()).ToMoon, there) < 0.12f);
	Click("Lighting/moon 1");
	Rest();
	CHECK(The<Atmosphere>().MoonPhase == 0.125f);
	CHECK(glm::distance(HeavensOf(The<Atmosphere>()).ToMoon, there) < 0.12f);
	CHECK(Steps() == before + 2);

	TypeInto("Lighting/###Shadow", "50"); // Of its other side.
	CHECK(The<Atmosphere>().MoonPhase == 0.75f);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK(The<Atmosphere>().MoonPhase == 0.125f);

	// All between them as well, in one step.
	const ImVec2 from = PlaceOf("Lighting/moon 1"), to = PlaceOf("Lighting/moon 2");
	Drag(from, {(from.x + to.x) / 2, from.y});
	Rest();
	CHECK(The<Atmosphere>().MoonPhase == doctest::Approx(0.1875).epsilon(0.05));
	CHECK(Steps() == before + 3);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK(The<Atmosphere>().MoonFollowsDate);
}

TEST_CASE_FIXTURE(LightFixture, "Without an atmosphere the simple lighting turns the scene's light")
{
	Put(R"({"Transform": {}, "DirectionalLight": {}})", "Lamp");
	Put(R"({"Sky": {}})", "Backdrop");
	ShowPanel();
	CHECK_FALSE(Has("Lighting/###Time of Day"));
	TypeInto("Lighting/###Height", "40");
	TypeInto("Lighting/###Direction", "-70");
	const vec3 toSun = The<Transform>().Rotation * vec3(0, 0, 1);
	CHECK(glm::degrees(std::asin(toSun.y)) == doctest::Approx(40).epsilon(0.001));
	CHECK(glm::degrees(std::atan2(toSun.x, toSun.z)) == doctest::Approx(-70).epsilon(0.001));
	const ImVec2 size = PlaceOf("Lighting/###Size");
	Drag(size, {size.x + 20, size.y}); // In small steps, as small as its values are.
	Rest();
	CHECK(The<DirectionalLight>().ShadowSoftness == doctest::Approx(0.08).epsilon(0.002));
}

TEST_CASE_FIXTURE(LightFixture, "A light below something that is turned shows where the sun stands in the world")
{
	const std::string parent = Put(R"({"Transform": {"Rotation": [90, 0, 0]}})", "Turned");
	const std::string light = Put(R"({"Transform": {}, "DirectionalLight": {}})", "Lamp");
	Run("Entity.Reparent", R"({"Entities": [")" + light + R"("], "Parent": ")" + parent + R"("})");
	ShowPanel();
	TypeInto("Lighting/###Height", "40");
	TypeInto("Lighting/###Direction", "-70");
	const Entity entity = Scene().Find(*EntityId::Parse(light));
	const vec3 toSun = glm::normalize(vec3(WorldMatrix(Scene(), entity) * vec4(0, 0, 1, 0)));
	CHECK(glm::degrees(std::asin(toSun.y)) == doctest::Approx(40).epsilon(0.001));
	CHECK(glm::degrees(std::atan2(toSun.x, toSun.z)) == doctest::Approx(-70).epsilon(0.001));
}

TEST_CASE_FIXTURE(LightFixture, "The simple lighting leaves out what is not seen")
{
	Put(R"({"Sky": {}, "DirectionalLight": {}, "Transform": {}})", "Plain");
	ShowPanel();
	CHECK(Has("Lighting/###Height"));
	CHECK(Has("Lighting/Plain Sky"));
	Put(R"({"Atmosphere": {}})");
	CHECK_FALSE(Has("Lighting/###Height"));
	CHECK_FALSE(Has("Lighting/Plain Sky"));
}

TEST_CASE_FIXTURE(LightFixture, "A bar goes as far as is usual, and a typed number as far as is valid")
{
	Put(R"({"Atmosphere": {}, "PostEffects": {"Exposure": 9}})");
	ShowPanel();
	Wheel(PlaceOf("Lighting/###Clouds"), -20);
	const auto now = [&] { return The<PostEffects>().Exposure; };
	// There and back again in one drag, which begins beyond the usual end.
	const ImVec2 at = PlaceOf("Lighting/###Exposure");
	MoveTo(at);
	Button(true);
	MoveTo({at.x - 60, at.y});
	MoveTo({at.x - 120, at.y});
	const float lowest = now();
	CHECK(lowest < 5);
	MoveTo({at.x - 60, at.y});
	MoveTo({at.x - 10, at.y});
	CHECK(now() > 5);
	Button(false);
	Rest();
	TypeInto("Lighting/###Exposure", "20");
	CHECK(now() == 20);
	TypeInto("Lighting/###Exposure", "80");
	CHECK(now() == 30); // The most there is.

	// Small ones go in small steps.
	const ImVec2 glow = PlaceOf("Lighting/###Glow");
	Drag(glow, {glow.x + 20, glow.y});
	Rest();
	CHECK(The<PostEffects>().Bloom == doctest::Approx(0.065).epsilon(0.002));
}

TEST_CASE_FIXTURE(LightFixture, "The sun's icon is moved, and the sun stays")
{
	Put(R"({"Atmosphere": {}})");
	LookFromTheSouth();
	Press(ImGuiKey_W);
	Rest();
	const Atmosphere before = The<Atmosphere>();
	const size_t steps = Steps();
	const ImVec2 arrow = PlaceOf("Viewport/Move X");
	Drag(arrow, {arrow.x + 80, arrow.y});
	Rest();
	CHECK(The<Atmosphere>() == before);
	const vec3 place = The<Transform>().Position;
	CHECK(place.x > 0.2f);
	CHECK(place.y == doctest::Approx(3));
	CHECK(Steps() == steps + 1);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK_THROWS(The<Transform>());

	// Esc puts it back as well, without a trace.
	MoveTo(PlaceOf("Viewport/Move X"));
	Button(true);
	MoveTo({arrow.x + 40, arrow.y});
	MoveTo({arrow.x + 80, arrow.y});
	CHECK(The<Transform>().Position.x > 0.2f);
	Press(ImGuiKey_Escape);
	Button(false);
	Rest();
	CHECK_THROWS(The<Transform>());
	CHECK(Steps() == steps);
}

TEST_CASE_FIXTURE(LightFixture, "The sun's icon is found although it has no place of its own")
{
	const std::string id = Put(R"({"Atmosphere": {}})");
	Run("View.Set", R"({"From": [40, 3, 0], "At": [80, 3, 0]})");
	Run("View.Frame", R"({"Entities": [")" + id + R"("]})");
	Rest();
	const ImRect picture = Item("Viewport/picture").Place;
	const ImVec2 icon = PlaceOf("Viewport/icon " + id), middle = picture.GetCenter();
	CHECK(std::abs(icon.x - middle.x) < 3);
	CHECK(std::abs(icon.y - middle.y) < 3);
	Run("Selection.Set", R"({"Entities": []})");
	Rest();
	ClickAt(icon);
	REQUIRE(Shared().Selected().size() == 1);
	CHECK(Shared().Selected().front().ToText() == id);
}

TEST_CASE_FIXTURE(LightFixture, "Whoever turns the sun's icon turns the sun")
{
	const std::string id = Put(R"({"Atmosphere": {}, "Transform": {"Position": [0, 3, 0]}})");
	LookFromTheSouth();
	Press(ImGuiKey_E);
	Rest();
	const Transform place = The<Transform>();
	const vec3 before = HeavensOf(The<Atmosphere>()).ToSun;
	const size_t steps = Steps();
	const ImVec2 ring = PlaceOf("Viewport/Rotate Y");
	Drag(ring, {ring.x + 60, ring.y});
	Rest();
	const vec3 after = HeavensOf(The<Atmosphere>()).ToSun;
	CHECK(glm::distance(before, after) > 0.05f);
	CHECK(after.y == doctest::Approx(before.y).epsilon(0.01)); // Around the vertical it stays as high.
	CHECK(The<Transform>().Position == place.Position);
	CHECK(The<Transform>().Rotation == place.Rotation);
	CHECK(Steps() == steps + 1);
	CHECK(Editor->GetHistory().Steps().back().Label == "Turn the sun");
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK(HeavensOf(The<Atmosphere>()).ToSun == before);
}

TEST_CASE_FIXTURE(LightFixture, "Whoever makes the sun's icon larger makes the sun larger")
{
	Put(R"({"Atmosphere": {}, "Transform": {"Position": [0, 3, 0]}})");
	LookFromTheSouth();
	Press(ImGuiKey_R);
	Rest();
	const ImVec2 middle = PlaceOf("Viewport/picture"), handle = PlaceOf("Viewport/Scale X");
	Drag(handle, {handle.x + (handle.x - middle.x), handle.y});
	Rest();
	CHECK(The<Atmosphere>().SunSize > 1.5f);
	CHECK(The<Transform>().Scale == vec3(1));
}

TEST_CASE_FIXTURE(LightFixture, "The scale of a directional light softens its shadows")
{
	Put(R"({"DirectionalLight": {}, "Transform": {"Position": [0, 3, 0]}})", "Lamp");
	LookFromTheSouth();
	Press(ImGuiKey_R);
	Rest();
	const ImVec2 middle = PlaceOf("Viewport/picture"), handle = PlaceOf("Viewport/Scale X");
	Drag(handle, {handle.x + (handle.x - middle.x), handle.y});
	Rest();
	CHECK(The<DirectionalLight>().ShadowSoftness > 0.045f);
	CHECK(The<Transform>().Scale == vec3(1));
}

TEST_SUITE_END();
