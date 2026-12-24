#include "Editor/Window/Modelling/DrawParts.h"

#include "Editor/Window/ItemBook.h"
#include "Engine/World/Transform.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

using namespace Modelling;

constexpr double DegreesPerRadian = 57.29577951308232;

vec4 InkOf(ImU32 color)
{
	const ImVec4 ink = ImGui::ColorConvertU32ToFloat4(color);
	return {ink.x, ink.y, ink.z, ink.w};
}

bool IsSame(const dvec2& a, const dvec2& b)
{
	return glm::length(b - a) < 1e-6;
}

} // namespace

// --- the plane ---

bool Sheet::IsEdgeOn(const ModelWork& work) const
{
	return work.IsParallel() && std::abs(glm::dot(work.Way, Up)) < 0.03;
}

std::optional<dvec2> Sheet::UnderPointer(const ModelWork& work) const
{
	const double along = glm::dot(work.Way, Up);
	const double distance = std::abs(along) > 1e-6 ? glm::dot(At - work.From, Up) / along : -1;
	if (distance <= 0 || distance > 3000 || IsEdgeOn(work))
		return {};
	return Flat(work.From + work.Way * distance);
}

std::optional<double> Sheet::HeightAt(const dvec2& flat, const ModelWork& work) const
{
	const dvec3 foot = Place(flat);
	const double along = glm::dot(Up, work.Way), across = 1 - along * along;
	if (work.IsParallel() && across < 0.03) // As from straight above: then the pointer's way up the screen counts.
	{
		const std::optional<ImVec2> at = work.OnScreen(foot);
		if (!at)
			return {};
		return double((at->y - ImGui::GetIO().MousePos.y) / Pixels(1)) * work.MetresPerPoint(foot);
	}
	if (across < 0.002)
		return {};
	return (along * glm::dot(work.Way, foot - work.From) - glm::dot(Up, foot - work.From)) / across;
}

Placement Sheet::PlaceOf(const dvec3& local) const
{
	return {vec3(Clean(At + Right * local.x + Up * local.y - Ahead * local.z)),
		quat(glm::normalize(glm::quat_cast(dmat3(Right, Up, -Ahead))))};
}

Sheet SquareTo(const dvec3& at, const dvec3& up)
{
	Sheet sheet;
	const dvec3 way = Direction(up);
	const dvec3 toward = std::abs(way.y) > 0.7 ? dvec3(0, 0, -1) : dvec3(0, 1, 0);
	sheet.Up = way;
	sheet.Ahead = Direction(toward - way * glm::dot(way, toward));
	sheet.Right = glm::cross(sheet.Ahead, way);
	sheet.At = way * glm::dot(way, at);
	return sheet;
}

Sheet SheetOn(const ModelWork::Spot& spot)
{
	dvec3 up = Direction(spot.Normal);
	if (std::abs(up.y) > 0.985)
		up = {0, up.y > 0 ? 1.0 : -1.0, 0};
	else if (std::abs(up.y) < 0.09)
		up = Direction({up.x, 0, up.z});
	for (int i = 0; i < 3; i++)
		if (const double along = up[i]; std::abs(along) > 0.99995) // One of the world's axes: exactly that.
		{
			up = dvec3(0.0);
			up[i] = along > 0 ? 1 : -1;
		}
	return SquareTo(spot.At, up);
}

double CellOf(const ModelWork& work)
{
	return Clean(double(work.Shared.Settings().Snapping.MoveStep));
}

double GridStep(const ModelWork& work)
{
	return work.HasCtrl() ? 0 : CellOf(work);
}

dvec2 Snapped(const dvec2& place, double step)
{
	return {Snapped(place.x, step), Snapped(place.y, step)};
}

std::optional<UnderPointer> FindUnderPointer(const ModelWork& work)
{
	if (!work.IsOver)
		return {};
	if (work.Made.IsOnSurface)
		if (const std::optional<ModelWork::Spot> spot = work.SurfaceOn(work.From, work.Way))
			return UnderPointer{SheetOn(*spot), spot->At};
	Sheet on = SquareTo({0, work.Made.PlaneHeight(), 0}, {0, 1, 0});
	if (on.IsEdgeOn(work)) // Then the upright one through what the view is turned round.
	{
		const double cell = CellOf(work);
		const dvec3 center = work.Center();
		const bool isAlongX = std::abs(work.Way.x) > std::abs(work.Way.z);
		on = SquareTo({Snapped(center.x, cell), 0, Snapped(center.z, cell)},
			isAlongX ? dvec3(work.Way.x > 0 ? -1 : 1, 0, 0) : dvec3(0, 0, work.Way.z > 0 ? -1 : 1));
	}
	if (const std::optional<dvec2> at = on.UnderPointer(work))
		return UnderPointer{on, on.Place(*at)};
	return {};
}

Sheet LaidOn(const ModelWork& work, Sheet on, const EditMesh& mesh)
{
	if (!work.Made.IsOnSurface)
		return on;
	constexpr double Most = 0.1; // Where the surface rises more than that there is a kerb or a slope: it goes into it.
	double rise = 0;
	const auto look = [&](const dvec3& p)
	{
		const dvec3 from = on.Place({p.x, -p.z}, p.y + Most);
		if (const std::optional<ModelWork::Spot> spot = work.SurfaceOn(from, -on.Up))
			rise = std::max(rise, Most - glm::length(from - spot->At));
	};
	for (size_t i = 0; i < mesh.Triangles.size(); i += 1 + mesh.Triangles.size() / 64)
	{
		dvec3 middle{0.0};
		for (const uint32_t point : mesh.Triangles[i].At)
		{
			look(mesh.Points[point]);
			middle += mesh.Points[point] / 3.0;
		}
		look(middle);
	}
	on.At += on.Up * (rise + 0.01);
	return on;
}

// --- what is seen ---

void Sketch::Line(const dvec3& from, const dvec3& to, ImU32 color, float width, float behind)
{
	// What is bright has a dark rim, or it is lost on a pavement in the sun.
	if (((color >> IM_COL32_R_SHIFT) & 255) > 200)
		m_Preview.Lines.push_back({vec3(from), vec3(to),
			InkOf(IM_COL32(12, 14, 17, ((color >> IM_COL32_A_SHIFT) & 255) * 3 / 5)), Pixels(width + 2), behind});
	m_Preview.Lines.push_back({vec3(from), vec3(to), InkOf(color), Pixels(width), behind});
}

void Sketch::Line(std::span<const dvec3> points, bool isClosed, ImU32 color, float width, float behind)
{
	const size_t before = m_Preview.Lines.size();
	for (size_t i = 0; i + (isClosed ? 0 : 1) < points.size(); i++)
		Line(points[i], points[(i + 1) % points.size()], color, width, behind);
	// All rims first: else each lies over the end of the piece before.
	std::stable_partition(m_Preview.Lines.begin() + static_cast<ptrdiff_t>(before), m_Preview.Lines.end(),
		[&](const RenderLine& line) { return line.Width > Pixels(width); });
}

void Sketch::Face(const std::array<dvec3, 4>& corners, ImU32 color, float behind)
{
	m_Preview.Faces.push_back(
		{{vec3(corners[0]), vec3(corners[1]), vec3(corners[2]), vec3(corners[3])}, InkOf(color), behind});
}

void Sketch::Mesh(const EditMesh& mesh, const Sheet& on, ImU32 color)
{
	const auto at = [&](uint32_t point)
	{
		const dvec3& p = mesh.Points[point];
		return on.Place({p.x, -p.z}, p.y);
	};
	for (const EditTriangle& triangle : mesh.Triangles)
		Face({at(triangle.At[0]), at(triangle.At[1]), at(triangle.At[2]), at(triangle.At[2])}, color);
}

void Sketch::Grid(const Sheet& on, const dvec2& round)
{
	const double cell = CellOf(m_Work), least = 7 * m_Work.MetresPerPoint(on.Place(round));
	int together = 1; // Cells that would be narrower than that.
	for (const int next : {2, 4, 10, 20, 40, 100, 200, 400, 1000})
		if (cell * together < least)
			together = next;
	const double step = cell * together;
	constexpr int Reach = 12, Parts = 4;
	const dvec2 middle = Snapped(round, step);
	const double most = (Reach + 0.5) * step;
	for (int k = -Reach; k <= Reach; k++)
		for (const bool isAcross : {false, true})
		{
			const double side = (isAcross ? middle.y : middle.x) + k * step,
						 off = side - (isAcross ? round.y : round.x);
			const double mark = side / std::max(1.0, 5 * step);
			const bool isStrong = std::abs(mark - std::round(mark)) < 1e-3;
			for (int part = -Parts; part < Parts; part++)
			{
				const double from = part * most / Parts, to = (part + 1) * most / Parts,
							 away = std::hypot(off, (from + to) / 2) / most;
				const float alpha = static_cast<float>(std::clamp(1.05 - away, 0.0, 1.0)) * (isStrong ? 0.5f : 0.22f);
				if (alpha < 0.02f)
					continue;
				const auto at = [&](double along)
				{ return on.Place(isAcross ? dvec2(round.x + along, side) : dvec2(side, round.y + along)); };
				Line(at(from), at(to), IM_COL32(255, 255, 255, static_cast<int>(alpha * 255)), isStrong ? 1.4f : 1.0f,
					0.4f);
			}
		}
}

void Sketch::Cross(const Sheet& on, const dvec3& at, double points)
{
	const double arm = points * m_Work.MetresPerPoint(at);
	for (const dvec3& way : {on.Right, on.Ahead})
		Line(at - way * arm, at + way * arm, s_DrawnInk, 2, 0.6f);
}

void Sketch::Axis(const dvec3& at, const dvec3& along)
{
	const double far = 400 * m_Work.MetresPerPoint(at);
	Line(at - along * far, at + along * far, IM_COL32(255, 255, 255, 170), 1.4f, 0.5f);
}

void DrawPoint(ImDrawList* list, ImVec2 at, bool isHot, const std::string& name, bool isLesser)
{
	const float radius = Pixels(isLesser ? 3.5f : 4.5f) + (isHot ? Pixels(1.5f) : 0);
	list->AddCircleFilled(at, radius + Pixels(1.5f), IM_COL32(12, 13, 14, 200));
	list->AddCircleFilled(at, radius, isHot ? s_Colors.AccentHot : isLesser ? s_DrawnInk : s_Colors.Bright);
	NamePlace(at, name.c_str());
}

std::string Sentence(std::string text)
{
	if (!text.empty())
		text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
	return text;
}

// --- the pen ---

bool Pen::End(Drawing& drawing, const Rules& rules)
{
	if (drawing.HasEnded || drawing.Points.size() < rules.Least)
		return false;
	drawing.HasEnded = true;
	drawing.IsClosed |= rules.AlwaysCloses;
	return true;
}

bool Pen::Use(const ModelWork& work, Drawing& drawing, const Rules& rules)
{
	std::vector<dvec2>& points = drawing.Points;
	const bool isOver = work.IsFree && work.IsOver, isFirst = points.empty(), hasCtrl = work.HasCtrl();
	if (isFirst && isOver && (!drawing.IsPlaced || hasCtrl))
	{
		const std::optional<UnderPointer> under = FindUnderPointer(work);
		if (!under)
		{
			m_Next.reset();
			return false;
		}
		m_Over = under->On;
		if (hasCtrl && work.IsPressed) // The plane is put there, before anything is drawn on it.
		{
			drawing.On = m_Over;
			drawing.IsPlaced = true;
			return false;
		}
	}
	const Sheet on = isFirst && hasCtrl ? m_Over : SheetOf(drawing);
	std::optional<dvec2> at;
	if (isOver || IsBusy())
		at = on.UnderPointer(work);
	if (at && rules.IsRound && (m_Held == 1 || (!IsBusy() && points.size() == 1))) // Its radius keeps to the grid.
	{
		const dvec2 out = *at - points[0];
		const double radius = glm::length(out);
		at = points[0] + out * (radius > 1e-6 ? Snapped(radius, GridStep(work)) / radius : 0);
	}
	else if (at)
		at = Snapped(*at, isFirst && hasCtrl ? CellOf(work) : GridStep(work));

	if (IsBusy())
		return DragHeld(work, drawing, rules, at);
	m_Hot = -1;
	if (isOver)
		for (size_t i = 0; i < points.size(); i++)
			if (work.IsNearPointer(drawing.On.Place(points[i])))
				m_Hot = static_cast<int>(i);
	const bool canClose = rules.Closes && points.size() > 2;
	m_Next = drawing.HasEnded || m_Hot >= 0 ? std::nullopt : at;
	if (!drawing.HasEnded && m_Hot == 0 && canClose)
		m_Next = points[0];
	if (isOver && work.IsPressed)
	{
		m_PressedAt = ImGui::GetIO().MousePos;
		m_IsMoving = false;
		if (m_Hot >= 0)
		{
			m_Held = m_Hot;
			m_Before = points;
			return false;
		}
		if (!drawing.HasEnded && at)
			return Put(work, drawing, rules, on, *at);
	}
	// Pulled open with the button held.
	const ImVec2 pointer = ImGui::GetIO().MousePos;
	const bool isPulled = std::hypot(pointer.x - m_PressedAt.x, pointer.y - m_PressedAt.y) > Pixels(8);
	if (work.IsReleased && at && !drawing.HasEnded && points.size() == 1 && rules.Most == 2 && isPulled)
		return Put(work, drawing, rules, on, *at);
	return false;
}

bool Pen::DragHeld(const ModelWork& work, Drawing& drawing, const Rules& rules, const std::optional<dvec2>& at)
{
	std::vector<dvec2>& points = drawing.Points;
	const size_t held = static_cast<size_t>(m_Held);
	const ImVec2 pointer = ImGui::GetIO().MousePos;
	if (std::hypot(pointer.x - m_PressedAt.x, pointer.y - m_PressedAt.y) > Pixels(4))
		m_IsMoving = true;
	if (m_IsMoving && at)
	{
		if (rules.IsRound && held == 0 && points.size() > 1) // The whole circle goes along.
			points[1] += *at - points[0];
		points[held] = *at;
	}
	m_Next.reset();
	if (work.IsHeld)
		return false;
	m_Held = -1;
	if (m_IsMoving || drawing.HasEnded)
		return false;
	// A click on the first closes it, one on the last ends it.
	if (held == 0 && rules.Closes && points.size() > 2)
		drawing.IsClosed = true;
	return (drawing.IsClosed || held + 1 == points.size()) && End(drawing, rules);
}

bool Pen::Put(const ModelWork& work, Drawing& drawing, const Rules& rules, const Sheet& on, const dvec2& at)
{
	std::vector<dvec2>& points = drawing.Points;
	if (!points.empty() && IsSame(at, points.back())) // On the grid that can be away from the pointer.
		return work.IsDoubleClicked && End(drawing, rules);
	if (rules.Closes && points.size() > 2 && IsSame(at, points[0]))
	{
		drawing.IsClosed = true;
		return End(drawing, rules);
	}
	if (points.empty())
	{
		drawing.On = on;
		drawing.IsPlaced = true;
	}
	points.push_back(at);
	m_Next.reset();
	return points.size() >= rules.Most && End(drawing, rules);
}

bool Pen::Escape(Drawing& drawing)
{
	if (!IsBusy())
		return false;
	drawing.Points = m_Before;
	m_Held = -1;
	return true;
}

void Pen::Show(const ModelWork& work, const Drawing& drawing, Sketch& sketch, bool hasLine) const
{
	const std::vector<dvec2>& points = drawing.Points;
	const Sheet& on = points.empty() && work.HasCtrl() ? m_Over : SheetOf(drawing);
	if (!drawing.HasEnded || IsBusy())
	{
		if (IsBusy())
			sketch.Grid(on, points[static_cast<size_t>(m_Held)]);
		else if (m_Next || !points.empty())
			sketch.Grid(on, m_Next ? *m_Next : points.back());
	}
	if (points.empty() && m_Next)
	{
		const dvec3 at = on.Place(*m_Next);
		sketch.Cross(on, at, 9);
		sketch.Line(at, at + on.Up * (27 * work.MetresPerPoint(at)), s_DrawnInk, 2, 0.6f); // Which way it goes up.
	}
	if (!hasLine)
		return;
	std::vector<dvec3> line;
	for (const dvec2& point : points)
		line.push_back(on.Place(point));
	sketch.Line(line, drawing.IsClosed, s_DrawnInk, 2.2f, 0.5f);
	if (m_Next && !line.empty() && !drawing.HasEnded)
		sketch.Line(line.back(), on.Place(*m_Next), s_NextInk, 1.8f, 0.5f);
}

void Pen::DrawOver(const ModelWork& work, const Drawing& drawing, ImDrawList* list, bool hasReading) const
{
	const std::vector<dvec2>& points = drawing.Points;
	for (size_t i = 0; i < points.size(); i++)
		if (const std::optional<ImVec2> at = work.OnScreen(drawing.On.Place(points[i])))
			DrawPoint(list, *at, static_cast<int>(i) == m_Hot || static_cast<int>(i) == m_Held,
				std::format("Point {}", i + 1));
	if (!hasReading || points.empty())
		return;
	const size_t count = points.size();
	if (IsBusy() && m_IsMoving)
	{
		const size_t i = static_cast<size_t>(m_Held);
		std::string text;
		if (i > 0 || drawing.IsClosed)
			text = MetresText(glm::length(points[i] - points[(i + count - 1) % count]));
		if (i + 1 < count || drawing.IsClosed)
			text += (text.empty() ? "" : "  |  ") + MetresText(glm::length(points[(i + 1) % count] - points[i]));
		if (!text.empty())
			DrawReading(work, list, text);
	}
	else if (m_Next && !drawing.HasEnded && !IsSame(*m_Next, points.back()))
	{
		const dvec2 to = *m_Next - points.back();
		double degrees = std::abs(std::atan2(to.y, to.x)) * DegreesPerRadian;
		if (count > 1) // Between the last piece and the next: straight on is 180.
		{
			const dvec2 last = points[count - 1] - points[count - 2];
			degrees = 180 - std::abs(std::atan2(last.x * to.y - last.y * to.x, glm::dot(last, to))) * DegreesPerRadian;
		}
		DrawReading(work, list, std::format("{}  |  {:.0f}°", MetresText(glm::length(to)), degrees));
	}
}

// --- what comes of it ---

ToolOutcome::Thing ThingOf(
	EditMesh mesh, const Sheet& on, const ShapeLook& look, const char* name, std::optional<dvec3> middle)
{
	const Extent box = BoxOf(mesh);
	dvec3 origin = middle.value_or(box.Middle());
	origin.y = look.Pivot == PivotKind::Base ? box.Min.y : look.Pivot == PivotKind::Top ? box.Max.y : box.Middle().y;
	Move(mesh, -origin);
	return {.Name = name, .Place = on.PlaceOf(origin), .Mesh = std::move(mesh), .Materials = {look.Material}};
}

std::optional<ToolOutcome::Thing> ThingOf(std::vector<Spline> lines)
{
	Extent box;
	for (const Spline& line : lines)
		for (const dvec3& point : LineOf(line, 0.05))
			box.Add(point);
	if (box.IsEmpty())
		return {};
	const vec3 at(Clean(dvec3(box.Middle().x, box.Min.y, box.Middle().z)));
	for (Spline& line : lines)
		for (SplineKnot& knot : line.Knots)
			knot.At = Clean(knot.At - dvec3(at));
	return ToolOutcome::Thing{.Name = "Spline", .Place = {.Position = at}, .Lines = std::move(lines)};
}

void Transform(Spline& line, const dmat4& by)
{
	for (SplineKnot& knot : line.Knots)
	{
		knot.At = dvec3(by * dvec4(knot.At, 1));
		knot.In = dvec3(by * dvec4(knot.In, 0));
		knot.Out = dvec3(by * dvec4(knot.Out, 0));
	}
}

std::vector<SelectedLine> SelectedLines(const ModelWork& work)
{
	const World& world = work.Shared.Edited.Scene();
	std::vector<SelectedLine> lines;
	for (const EntityId id : work.Shared.Selected())
	{
		const Entity entity = world.Find(id);
		const Splines* splines = world.TryGet<Splines>(entity);
		if (!splines)
			continue;
		const dmat4 place(WorldMatrix(world, entity));
		for (const Spline& line : splines->Lines)
		{
			lines.push_back({id, line});
			Transform(lines.back().Line, place);
		}
	}
	return lines;
}

std::unique_ptr<ModelTool> MakeDrawTool(ToolId tool, ModelWork& work)
{
	switch (tool)
	{
	case ToolId::ExtrudePolygon:
		return MakePolygonTool(work);
	case ToolId::ExtrudePath:
		return MakePathTool(work);
	case ToolId::RevolvePath:
		return MakeRevolveTool(work, false);
	case ToolId::RevolveSpline:
		return MakeRevolveTool(work, true);
	case ToolId::DrawSpline:
		return MakeSplineTool(work);
	case ToolId::ExtractSpline:
		return MakeExtractTool(work);
	case ToolId::MeshSplines:
		return MakeFillTool(work);
	default:
		return nullptr;
	}
}

} // namespace Engine::Editor::Ui
