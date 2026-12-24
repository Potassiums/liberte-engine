#include "Editor/Window/Modelling/ModelTool.h"

#include "Editor/Window/ItemBook.h"
#include "Editor/Window/Widgets.h"

#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

const ToolText& TextOf(ToolId tool)
{
	static constexpr ToolText s_Texts[] = {
		{"Box", Icon::FormBox, "A box, by its width, depth and height"},
		{"Sphere", Icon::FormSphere, "A ball, by its radius"},
		{"Cylinder", Icon::FormCylinder, "A round pillar, by its radius and height"},
		{"Capsule", Icon::FormCapsule, "A pillar with round ends"},
		{"Cone", Icon::FormCone, "A round body that runs to a point"},
		{"Torus", Icon::FormTorus, "A ring"},
		{"Arrow", Icon::FormArrow, "An arrow that points up"},
		{"Rectangle", Icon::FormRectangle, "A flat rectangle, with round corners if you like"},
		{"Disc", Icon::FormDisc, "A flat disc, with a hole in it if you like"},
		{"Stairs", Icon::FormStairs, "Stairs: straight, floating, curved or spiral"},
		{"CubeGrid", Icon::CubeGrid,
			"Builds with cubes on a grid, on the mesh that is selected or anew: choose cells, pull them out, push them "
			"in"},
		{"Extrude Polygon", Icon::ExtrudePolygon, "Draw an outline, then pull it up to a body"},
		{"Extrude Path", Icon::ExtrudePath, "Draw a line that becomes a wall or a ramp"},
		{"Revolve Path", Icon::RevolvePath, "Draw an outline that is turned round an axis, as on a lathe"},
		{"Revolve Spline", Icon::RevolveSpline, "Turns the line that is selected round an axis"},
		{"Draw Spline", Icon::DrawSpline, "Draw a curved line, point by point"},
		{"Extract Spline", Icon::ExtractSpline, "Makes lines of the edges of the mesh that is selected"},
		{"Mesh Splines", Icon::MeshSplines, "Fills the lines that are selected: flat, as a tube or as a ribbon"},
		{"", Icon::None, ""},
	};
	static_assert(std::size(s_Texts) == s_ToolCount + 1);
	return s_Texts[static_cast<size_t>(tool)];
}

ModelWork::Sight ModelWork::SightAt(ImVec2 screen) const
{
	const Ray ray = Seen.RayAt({screen.x - Low.x, screen.y - Low.y});
	return {dvec3(ray.From), glm::normalize(dvec3(ray.Direction))};
}

dvec3 ModelWork::WayTo(const dvec3& place) const
{
	return -dvec3(Seen.ToEye(vec3(place)));
}

std::optional<ImVec2> ModelWork::OnScreen(const dvec3& place) const
{
	const std::optional<vec2> point = Seen.PointOf(vec3(place));
	if (!point)
		return {};
	return ImVec2(Low.x + point->x, Low.y + point->y);
}

double ModelWork::MetresPerPoint(const dvec3& place) const
{
	return std::max(double(Seen.MetresPerPoint(vec3(place))) * double(Pixels(1)), 1e-5);
}

bool ModelWork::IsNearPointer(const dvec3& place, float points) const
{
	const std::optional<ImVec2> at = OnScreen(place);
	const ImVec2 pointer = ImGui::GetIO().MousePos;
	return at && std::hypot(at->x - pointer.x, at->y - pointer.y) < Pixels(points);
}

dvec3 ModelWork::Center() const
{
	return dvec3(Shared.Edited.View().Center());
}

double ModelWork::Step() const
{
	const GizmoSnapping& snapping = Shared.Settings().Snapping;
	return snapping.MovesInSteps != HasCtrl() ? Clean(double(snapping.MoveStep)) : 0;
}

std::optional<ModelWork::Spot> ModelWork::SurfaceOn(const dvec3& from, const dvec3& way) const
{
	if (!Scene && !Gathered)
	{
		const auto scene = std::make_shared<RenderScene>();
		Shared.Edited.GatherShown(*scene);
		Gathered = scene;
	}
	const World& world = Shared.Edited.Shown();
	const Entity hidden = world.Find(Hidden);
	const std::optional<SurfaceHit> hit =
		Shared.Edited.Shapes().Hit(Scene ? *Scene : *Gathered, {vec3(from), vec3(way)}, Seen.Eye.Rotation,
			[&](Entity entity) { return hidden == Entity::None || entity != hidden; });
	if (!hit)
		return {};
	return Spot{Clean(dvec3(hit->Position)), glm::normalize(dvec3(hit->Normal))};
}

// --- numbers and readings ---

double Clean(double metres)
{
	return std::round(metres * 1e5) / 1e5 + 0.0; // Not -0 either.
}

dvec3 Clean(const dvec3& place)
{
	return {Clean(place.x), Clean(place.y), Clean(place.z)};
}

double Snapped(double value, double step)
{
	return step > 0 ? std::round(value / step) * step : value;
}

std::string MetresText(double metres)
{
	if (std::abs(metres) < 0.005)
		metres = 0;
	const bool isShort = std::abs(metres * 10 - std::round(metres * 10)) < 1e-6;
	return std::format("{:.{}f} m", metres, isShort ? 1 : 2);
}

void DrawReading(const ModelWork& work, ImDrawList* list, std::string_view text)
{
	const ImVec2 pointer = ImGui::GetIO().MousePos;
	const float below = pointer.y + Pixels(20);
	const bool hasRoom = below + Pixels(26) <= work.High.y - Pixels(50);
	DrawReadingAt(work, list, {pointer.x + Pixels(18), hasRoom ? below : pointer.y - Pixels(38)}, text);
}

void DrawReadingAt(const ModelWork& work, ImDrawList* list, ImVec2 at, std::string_view text)
{
	PushFace(Face::Strong);
	const float height = Pixels(26), width = TextWidth(text) + Pixels(20);
	// Between the buttons of the viewport and those of the tool.
	const float left = work.Low.x + Pixels(6), top = work.Low.y + Pixels(38);
	at.x = std::floor(std::clamp(at.x, left, std::max(left, work.High.x - Pixels(6) - width)));
	at.y = std::floor(std::clamp(at.y, top, std::max(top, work.High.y - Pixels(50) - height)));
	list->AddRectFilled(at, {at.x + width, at.y + height}, s_Colors.Glass, height / 2);
	list->AddRect(at, {at.x + width, at.y + height}, s_Colors.GlassEdge, height / 2, 1.0f);
	TextIn(list, at, {at.x + width + 1, at.y + height}, text, s_Colors.Bright, 0.5f);
	PopFace();
	NamePlace({at.x + width / 2, at.y + height / 2}, std::string(text).c_str());
}

void DrawRemark(const ModelWork& work, ImDrawList* list, std::string_view text)
{
	const float height = Pixels(26),
				width = std::min(work.High.x - work.Low.x - Pixels(24), TextWidth(text) + Pixels(46));
	const ImVec2 at(std::floor((work.Low.x + work.High.x - width) / 2), work.High.y - Pixels(52) - height);
	list->AddRectFilled(at, {at.x + width, at.y + height}, s_Colors.Glass, height / 2);
	list->AddRect(at, {at.x + width, at.y + height}, s_Colors.GlassEdge, height / 2, 1.0f);
	DrawIcon(list, Icon::Info, {at.x + Pixels(9), at.y + std::floor((height - Pixels(16)) / 2)}, Pixels(16),
		s_Colors.Warning);
	TextIn(list, {at.x + Pixels(32), at.y}, {at.x + width - Pixels(10), at.y + height}, text, s_Colors.Bright);
}

} // namespace Engine::Editor::Ui
