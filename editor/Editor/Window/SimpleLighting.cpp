#include "Editor/Window/SimpleLighting.h"

#include "Editor/Window/ItemBook.h"
#include "Engine/Render/Components.h"
#include "Engine/Sky/Heavens.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace Engine::Editor::Ui
{

namespace
{

constexpr double s_Turn = 2 * std::numbers::pi;
constexpr const char* s_Phases[] = {"New Moon", "Crescent", "Half Moon", "Nearly Full", "Full Moon", "Nearly Full",
	"Half Moon", "Crescent", "New Moon"};
constexpr int s_LastPhase = int(std::size(s_Phases)) - 1;

// As it is seen from north of the equator: first the right side is lit, then the left one.
void DrawMoonFace(ImDrawList* list, ImVec2 middle, float radius, double phase)
{
	constexpr int steps = 16;
	list->AddCircleFilled(middle, radius, IM_COL32(58, 62, 72, 255));
	const float side = phase < 0.5 ? 1.0f : -1.0f, edge = float(std::cos(phase * s_Turn));
	if (edge > 0.995f)
		return;
	const auto at = [&](int step, float across)
	{
		const double angle = step * std::numbers::pi / steps;
		// Turned over for the left side, so that it is always gone round clockwise, as Dear ImGui wants it.
		return ImVec2(middle.x + radius * side * across * float(std::sin(angle)),
			middle.y - radius * side * float(std::cos(angle)));
	};
	for (int i = 0; i <= steps; i++)
		list->PathLineTo(at(i, 1));
	for (int i = steps - 1; i > 0; i--)
		list->PathLineTo(at(i, edge));
	list->PathFillConcave(IM_COL32(238, 234, 222, 255));
}

} // namespace

template <class T>
const T* SimpleLighting::Find(const char* component)
{
	const World& world = m_Workspace->Edited.Shown();
	for (const World::OutlineEntry& entry : world.Outline())
		if (const T* found = world.TryGet<T>(entry.At))
		{
			m_Of = world.IdOf(entry.At);
			m_Component = component;
			return found;
		}
	return nullptr;
}

void SimpleLighting::Draw(Workspace& workspace)
{
	m_Workspace = &workspace;
	m_Rows.Begin(workspace);
	const World& world = workspace.Edited.Shown();
	if (const Atmosphere* sky = Find<Atmosphere>("Atmosphere"))
		DrawAtmosphere(*sky);
	else // With an atmosphere neither of these is seen.
	{
		if (const DirectionalLight* light = Find<DirectionalLight>("DirectionalLight"))
			DrawSun(*light, world.Find(m_Of));
		DrawPlainSky();
	}
	DrawPicture();
	m_Rows.End();
}

void SimpleLighting::DrawAtmosphere(const Atmosphere& sky)
{
	ImGui::PushID("Sun");
	if (m_Rows.Section("Sun"))
	{
		Number("Time of Day", "Time", sky.Time, {.Low = 0, .High = 24, .Unit = "h"});
		Number("Direction", "North", sky.North, {.Low = -180, .High = 180, .Unit = "\u00b0", .Standard = 0.0});
		Number("Brightness", "SunIntensity", sky.SunIntensity, {.Low = 0, .High = 10, .Standard = 4.0});
		Number("Size", "SunSize", sky.SunSize, {.Low = 0.1, .High = 10, .Standard = 1.0});
		Color("Color", "Color", sky.Color);
	}
	ImGui::PopID();
	ImGui::PushID("Moon");
	if (m_Rows.Section("Moon"))
		DrawMoon(sky);
	ImGui::PopID();
	ImGui::PushID("Sky");
	if (m_Rows.Section("Sky"))
	{
		Number("Clouds", "Clouds", sky.Clouds, {.Low = 0, .High = 1, .Standard = 0.3});
		Number("Haze", "Haze", sky.Haze, {.Low = 0, .High = 10, .Standard = 1.0});
		Number("Stars", "Stars", sky.Stars, {.Low = 0, .High = 5, .Standard = 1.0});
	}
	ImGui::PopID();
}

void SimpleLighting::DrawMoon(const Atmosphere& sky)
{
	// Its shadow is set by hand from the first touch on, and it stays where it is in the sky.
	const Heavens now = HeavensOf(sky);
	double phase = now.MoonPhase;
	Edit edit = Moons(phase);
	double shadow =
		std::round((2 * phase - 1) * 100); // None at the full moon, and to each side of that from another side.
	if (const Edit fine =
			m_Rows.Number("Shadow", shadow, {.Low = -100, .High = 100, .Step = 0.5, .HasBar = true, .Unit = "%"}))
	{
		edit = fine;
		phase = (shadow / 100 + 1) / 2;
	}
	if (edit)
	{
		Json values = Json::MakeObject({{"MoonPhase", phase}});
		if (sky.MoonFollowsDate)
		{
			values.Set("MoonFollowsDate", false);
			values.Set("MoonBehind", now.MoonBehind);
		}
		Change(edit, std::move(values));
	}
	bool follows = sky.MoonFollowsDate;
	if (m_Rows.Switch("Follow the Date", follows, {.Standard = 1.0}))
		Change({.IsChanged = true, .IsDone = true}, Json::MakeObject({{"MoonFollowsDate", follows}}));
	Number("Brightness", "MoonIntensity", sky.MoonIntensity, {.Low = 0, .High = 10, .Standard = 1.0});
	Number("Size", "MoonSize", sky.MoonSize, {.Low = 0.1, .High = 20, .Standard = 1.0});
}

// From new over full to new again. A click takes the one that is seen there, and a drag all that lie between them.
Edit SimpleLighting::Moons(double& phase)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	ImDrawList* list = window->DrawList;
	const float left = window->InnerRect.Min.x + Pixels(10), width = window->InnerRect.Max.x - Pixels(10) - left,
				top = ImGui::GetCursorScreenPos().y, high = Pixels(40), each = width / float(s_LastPhase + 1),
				radius = std::max(2.0f, std::min(Pixels(12), each / 2 - Pixels(2))), y = top + high / 2;
	const auto placeOf = [&](double at) { return left + each * (0.5f + float(at) * float(s_LastPhase)); };
	ImGui::SetCursorScreenPos({left, top});
	ImGui::InvisibleButton("moon shapes", {std::max(1.0f, width), high});
	const bool isHeld = ImGui::IsItemActive(), isDone = ImGui::IsItemDeactivated(), isHovered = ImGui::IsItemHovered();
	const double pointed =
		std::clamp(double((ImGui::GetIO().MousePos.x - placeOf(0)) / (each * s_LastPhase)), 0.0, 1.0);
	const int nearest = int(std::lround(pointed * s_LastPhase)), current = int(std::lround(phase * s_LastPhase));
	for (int i = 0; i <= s_LastPhase; i++)
	{
		const ImVec2 middle(placeOf(double(i) / s_LastPhase), y);
		DrawMoonFace(list, middle, radius, i == current ? phase : double(i) / s_LastPhase);
		if (i == current)
			list->AddCircle(middle, radius + Pixels(2.5f), s_Colors.AxisZ, 0, Pixels(2));
		else if (isHovered && !isHeld && i == nearest)
			list->AddCircle(middle, radius + Pixels(2.5f), s_Colors.Dim, 0, Pixels(1));
		NamePlace(middle, std::format("moon {}", i).c_str());
	}
	Hint(s_Phases[nearest]);
	ImGui::SetCursorScreenPos({window->InnerRect.Min.x, top});
	ImGui::Dummy({1, high});
	if (!isHeld)
		return {.IsDone = isDone};
	// It holds on to the moons that are seen.
	const double there = double(nearest) / s_LastPhase, wanted = std::abs(pointed - there) < 0.02 ? there : pointed;
	const bool isChanged = std::abs(wanted - phase) > 1e-4;
	phase = wanted;
	return {.IsChanged = isChanged};
}

void SimpleLighting::DrawSun(const DirectionalLight& light, Entity entity)
{
	const World& world = m_Workspace->Edited.Shown();
	const Transform* place = world.TryGet<Transform>(entity);
	ImGui::PushID("Sun");
	if (m_Rows.Section("Sun"))
	{
		if (place)
		{
			const Entity parent = world.ParentOf(entity);
			const quat turned =
				parent == Entity::None ? quat(1, 0, 0, 0) : FromMatrix(WorldMatrix(world, parent)).Rotation;
			const vec3 toSun = turned * place->Rotation * vec3(0, 0, 1);
			double height = glm::degrees(std::asin(std::clamp(toSun.y, -1.0f, 1.0f))),
				   direction = glm::degrees(std::atan2(toSun.x, toSun.z));
			const Edit up = m_Rows.Number(
				"Height", height, {.Low = -89, .High = 89, .Step = 0.5, .HasBar = true, .Unit = "\u00b0"});
			const Edit around = m_Rows.Number(
				"Direction", direction, {.Low = -180, .High = 180, .Step = 0.5, .HasBar = true, .Unit = "\u00b0"});
			if (const Edit edit = up ? up : around)
			{
				const Transform now{.Rotation = glm::conjugate(turned) * FromEulerDegrees(vec3(-height, direction, 0))};
				Change(edit, Json::MakeObject({{"Rotation", *ToJson(now).Find("Rotation")}}), "Transform");
			}
		}
		Number("Brightness", "Intensity", light.Intensity, {.Low = 0, .High = 10, .Standard = 3.0});
		Number("Size", "ShadowSoftness", light.ShadowSoftness,
			{.Low = 0,
				.High = 1,
				.Step = 0.005,
				.Unit = "m",
				.Note = "How soft the edges of its shadows are",
				.Standard = 0.03});
		Color("Color", "Color", light.Color);
	}
	ImGui::PopID();
}

void SimpleLighting::DrawPlainSky()
{
	const Sky* sky = Find<Sky>("Sky");
	if (!sky)
		return;
	ImGui::PushID("Plain Sky");
	if (m_Rows.Section("Plain Sky"))
	{
		Color("Color", "Color", sky->Color);
		Number("Brightness", "Intensity", sky->Intensity, {.Low = 0, .High = 5, .Standard = 1.0});
	}
	ImGui::PopID();
}

void SimpleLighting::DrawPicture()
{
	const PostEffects* effects = Find<PostEffects>("PostEffects");
	if (!effects)
		return;
	ImGui::PushID("Picture");
	if (m_Rows.Section("Picture"))
	{
		Number("Exposure", "Exposure", effects->Exposure, {.Low = -5, .High = 5, .Standard = 0.0});
		Number("Glow", "Bloom", effects->Bloom, {.Low = 0, .High = 0.5, .Step = 0.005, .Standard = 0.04});
	}
	ImGui::PopID();
}

// `look`: where its bar ends. All else that is valid can be typed, and the bar goes as far as that then.
void SimpleLighting::Number(const char* name, const char* field, double value, RowLook look)
{
	// Else a drag would take the end down with it.
	const Json* was = m_Before && m_BeforeOf == m_Component ? m_Before->Fields.Find(field) : nullptr;
	const double other = was && was->IsNumber() ? was->AsReal() : value;
	look.Low = std::min({look.Low, value, other});
	look.High = std::max({look.High, value, other});
	const Field& about = *m_Workspace->Edited.Shown().Registry().Find(m_Component)->Description.FindField(field);
	look.Typed = std::pair(about.Min, about.Max);
	look.HasBar = true;
	const Edit edit = m_Rows.Number(name, value, look);
	Change(edit, Json::MakeObject({{field, value}}));
}

void SimpleLighting::Color(const char* name, const char* field, vec3 value)
{
	const Edit edit = m_Rows.Color(name, value);
	Change(edit, Json::MakeObject({{field, ToJson(value)}}));
}

void SimpleLighting::Change(const Edit& edit, Json values, const char* component)
{
	if (edit)
		m_Wishes.push_back({edit, m_Of, component ? component : m_Component, std::move(values)});
}

void SimpleLighting::CarryOut()
{
	for (Wish& wish : std::exchange(m_Wishes, {}))
	{
		const World& world = m_Workspace->Edited.Scene();
		const Entity entity = world.Find(wish.Of);
		if (entity == Entity::None)
			continue;
		if (!m_Before)
		{
			m_Before = world.Read(entity, wish.Component);
			m_BeforeOf = wish.Component;
		}
		if (wish.How.IsTakenBack && m_Before)
			wish.Values = m_Before->Fields;
		if (wish.How.IsChanged || wish.How.IsTakenBack)
			m_Workspace->Run("Component.Set",
				Json::MakeObject({{"Entities", Json::MakeArray({wish.Of.ToText()})}, {"Component", wish.Component},
					{"Values", std::move(wish.Values)}}),
				{.MergeKey = m_Workspace->DragKey()});
		if (wish.How.IsDone || wish.How.IsTakenBack)
		{
			m_Before.reset();
			m_Workspace->EndDrag();
		}
	}
}

} // namespace Engine::Editor::Ui
