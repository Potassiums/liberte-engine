// Draw Spline: a line through points that are put on what is there, or on one plane.
#include "Editor/Window/Modelling/DrawParts.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

using namespace Modelling;

enum class Curve : uint8_t
{
	Handles,
	Smooth,
	Straight,
};
constexpr RowChoice s_Curves[] = {
	{"Handles", "A drag while clicking pulls the handles, as with a pen; a click alone makes a corner"},
	{"Smooth", "It runs roundly through all its points"}, {"Straight", "From point to point"}};
constexpr RowChoice s_Grounds[] = {{"Surface", "Each point lies on what is under the pointer"},
	{"Plane", "All of it lies on one plane, that of the first point"}};

struct SplineOptions // Stay from one to the next.
{
	Curve Kind = Curve::Smooth;
	bool IsOnPlane = false;
	bool Follows = true;
	double Above = 0.02;
	bool operator==(const SplineOptions&) const = default;
};

struct SplinePoint
{
	SplineKnot Knot; // Without the distance above the surface.
	dvec3 Up{0, 1, 0};
	bool operator==(const SplinePoint&) const = default;
};

struct SplineState
{
	ShapeLook Look;
	std::vector<SplinePoint> Points;
	bool IsClosed = false, HasEnded = false;
	std::optional<Sheet> On; // Once there is a point, if it lies on a plane.
	SplineOptions Options;
	bool operator==(const SplineState&) const = default;
};

// A handle that lies on the surface too: else the line would go up and down in waves before a step. Not where it comes
// from far to a thing that stands across its way: laid on that, a long handle would go metres to the side.
dvec3 LaidFlat(const dvec3& handle, const dvec3& up)
{
	const double height = glm::dot(handle, up);
	return std::abs(height) > std::max(3.0, glm::length(handle) / 2) ? handle : handle - up * height;
}

class SplineTool final : public DrawnTool<SplineState>
{
public:
	explicit SplineTool(ModelWork& work) { m_Now.Options = work.Kept<SplineOptions>(); }

	void DrawSettings(ModelWork&, SettingRows& rows) override
	{
		std::vector<SplinePoint>& points = m_Now.Points;
		if (rows.Section("Draw Spline"))
		{
			SplineOptions& options = m_Now.Options;
			const Curve before = options.Kind;
			if (rows.Choice("Curve", options.Kind, s_Curves, {.Standard = static_cast<double>(Curve::Smooth)}))
				TurnInto(options.Kind, before);
			int ground = options.IsOnPlane;
			if (rows.Choice("Draw On", ground, s_Grounds, {.Standard = 0, .IsEnabled = points.empty()}))
				options.IsOnPlane = ground != 0;
			if (!options.IsOnPlane)
			{
				rows.Switch("Follow Surface", options.Follows,
					{.Note = "Between its points too it lies on the surface: it gets more of them where it has to",
						.Standard = 1});
				rows.Number("Above Surface", options.Above,
					{.Low = -100,
						.High = 100,
						.Unit = "m",
						.Note = "How far from the surface it runs. A little, so that what is made of it does not "
								"flicker in the ground",
						.Standard = 0.02});
			}
			rows.Switch("Closed", m_Now.IsClosed, {.IsEnabled = points.size() > 2});
		}
		if (m_Picked < 0 || m_Picked >= static_cast<int>(points.size()) || !rows.Section("Point"))
			return;
		SplineKnot& knot = points[static_cast<size_t>(m_Picked)].Knot;
		if (m_Now.Options.Kind != Curve::Straight &&
			rows.Switch("Corner", knot.Corner, {.Note = "The line has a kink here"}))
		{
			if (knot.Corner)
				knot.In = knot.Out = dvec3(0.0);
			else
				PullHandles(static_cast<size_t>(m_Picked));
		}
		rows.Place("Position", knot.At, {.Low = -1e6, .High = 1e6, .Unit = "m"});
		const RowButton remove{"Remove Point", Icon::Trash, "Del", "", false, CanRemove()};
		if (rows.Buttons({&remove, 1}, 1) == 0)
			Remove(m_Picked);
	}
	uint8_t Parts() const override { return m_Now.Options.IsOnPlane ? Placed : 0; }

	bool UseKeys(ModelWork&) override
	{
		if (!m_Now.HasEnded && !m_Now.Points.empty() && ImGui::IsKeyPressed(ImGuiKey_Backspace))
		{
			Remove(static_cast<int>(m_Now.Points.size()) - 1);
			return true;
		}
		if (m_Picked >= 0 && ImGui::IsKeyPressed(ImGuiKey_Delete))
		{
			if (CanRemove())
				Remove(m_Picked);
			return true;
		}
		return (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) &&
			   (End(false) || (!m_Now.HasEnded && !m_Now.Points.empty()));
	}
	bool Escape(ModelWork&) override
	{
		if (m_Held != Part::None)
		{
			m_Now.Points = m_Before;
			m_Now.On = m_BeforeOn;
			m_Held = Part::None;
			m_IsFresh = false;
			m_Picked = std::min(m_Picked, static_cast<int>(m_Now.Points.size()) - 1);
			return true;
		}
		if (m_Now.HasEnded || m_Now.Points.empty())
			return false;
		m_Now.Points.clear();
		m_Now.IsClosed = false;
		m_Now.On.reset();
		m_Picked = -1;
		return true;
	}
	bool IsWorthKeeping() const override { return !m_Now.Points.empty(); }
	const char* Help() const override
	{
		const bool hasHandles = m_Now.Options.Kind == Curve::Handles;
		if (m_Now.HasEnded)
			return hasHandles ? "Drag a point or a handle (Shift: only this one). Click a point: its settings. Del: "
								"remove it. Enter: accept, Esc: throw it away"
							  : "Drag a point to move it. Click it: its settings. Del: remove it. Enter: accept, Esc: "
								"throw it away";
		if (m_Now.Points.empty())
			return "Click: where the line begins. Ctrl: without the grid. Esc: end";
		return hasHandles
				   ? "Click: a corner. Click and drag: a round point. Double click or Enter: end it. On the first "
					 "point: close it. Backspace: one back. Esc: give it up"
				   : "Click: the next point. Double click or Enter: end it. On the first point: close it. "
					 "Backspace: one back. Ctrl: without the grid. Esc: give it up";
	}
	void DrawOver(ModelWork& work, ImDrawList* list) override
	{
		const int count = static_cast<int>(m_Now.Points.size());
		for (int i = 0; i < count; i++)
		{
			const auto isLit = [&](Part part)
			{ return (m_Hot == part && m_HotAt == i) || (m_Held == part && m_HeldAt == i); };
			const SplineKnot& knot = m_Now.Points[static_cast<size_t>(i)].Knot;
			if (m_Now.Options.Kind == Curve::Handles && i == m_Picked)
				for (const Part part : {Part::In, Part::Out})
				{
					const dvec3& handle = part == Part::In ? knot.In : knot.Out;
					const std::optional<ImVec2> at = work.OnScreen(Lifted(i) + handle);
					if (at && glm::length(handle) > 1e-6)
						DrawPoint(list, *at, isLit(part), part == Part::In ? "Handle In" : "Handle Out", true);
				}
			if (const std::optional<ImVec2> at = work.OnScreen(Lifted(i)))
			{
				DrawPoint(list, *at, isLit(Part::Point), std::format("Point {}", i + 1));
				if (i == m_Picked && m_Now.HasEnded)
					list->AddCircle(*at, Pixels(8.5f), s_Colors.AccentHot, 0, Pixels(1.5f));
			}
		}
		if (m_Next && count > 0 && !m_Now.HasEnded && m_Hot == Part::None)
			if (const double metres = glm::length(m_Next->Knot.At - m_Now.Points.back().Knot.At); metres > 1e-6)
				DrawReading(work, list, MetresText(metres));
		DrawnTool::DrawOver(work, list);
	}

protected:
	bool Work(ModelWork& work) override
	{
		work.Kept<SplineOptions>() = m_Now.Options;
		m_Next.reset();
		m_Hot = Part::None;
		if (m_Held != Part::None)
			DragHeld(work);
		else if (work.IsFree && work.IsOver)
			Point(work);
		if (!m_Made || !(*m_Made == m_Now))
		{
			m_Made = m_Now;
			m_Line = LineThrough(m_Now.Points, m_Now.IsClosed, m_Now.Options.Follows ? &work : nullptr);
			m_Thing = m_Now.Points.size() > 1 ? ThingOf(std::vector{m_Line}) : std::nullopt;
		}
		return m_Held == Part::None;
	}
	void See(ModelWork&, Sketch& sketch) override
	{
		const std::vector<SplinePoint>& points = m_Now.Points;
		if (m_Now.Options.IsOnPlane && !m_Now.HasEnded && (m_Next || m_Held != Part::None))
		{
			const Sheet& on = m_Now.On ? *m_Now.On : m_Over;
			sketch.Grid(on, on.Flat(m_Next ? m_Next->Knot.At : points[static_cast<size_t>(m_HeldAt)].Knot.At));
		}
		if (points.size() > 1)
			sketch.Line(LineOf(m_Line, 0.01), m_Line.IsClosed, s_DrawnInk, 2.4f, 0.5f);
		if (m_Next && points.empty())
			sketch.Cross(SquareTo({}, m_Next->Up), m_Next->Knot.At, 9);
		else if (m_Next && !m_Now.HasEnded)
			ShowNext(sketch);
		if (m_Now.Options.Kind == Curve::Handles && m_Picked >= 0 && m_Picked < static_cast<int>(points.size()))
		{
			const SplineKnot& knot = points[static_cast<size_t>(m_Picked)].Knot;
			for (const dvec3& handle : {knot.In, knot.Out})
				if (glm::length(handle) > 1e-6)
					sketch.Line(Lifted(m_Picked), Lifted(m_Picked) + handle, IM_COL32(255, 255, 255, 190), 1.3f, 0.6f);
		}
	}
	void WhenTaken(ModelWork&) override
	{
		m_Held = Part::None;
		m_IsFresh = false;
		m_Picked = std::min(m_Picked, static_cast<int>(m_Now.Points.size()) - 1);
		m_Thing.reset(); // Until the next picture.
		m_Made.reset();
	}
	const Sheet* DrawsOn() const override
	{
		return m_Now.On && (!m_Now.HasEnded || m_Held != Part::None) ? &*m_Now.On : nullptr;
	}

private:
	enum class Part : uint8_t
	{
		None,
		Point,
		In,
		Out,
	};

	dvec3 Lifted(int i) const
	{
		const SplinePoint& point = m_Now.Points[static_cast<size_t>(i)];
		return point.Knot.At + point.Up * (m_Now.Options.IsOnPlane ? 0 : m_Now.Options.Above);
	}
	bool CanRemove() const { return m_Now.Points.size() > 2 || !m_Now.HasEnded; }
	bool End(bool isClosed)
	{
		if (m_Now.HasEnded || m_Now.Points.size() < 2)
			return false;
		m_Now.IsClosed |= isClosed;
		m_Now.HasEnded = true;
		return true;
	}
	void Remove(int i)
	{
		m_Now.Points.erase(m_Now.Points.begin() + i);
		m_Picked = std::min(m_Picked, static_cast<int>(m_Now.Points.size()) - 1);
		m_Now.IsClosed &= m_Now.Points.size() > 2;
		if (m_Now.Points.empty())
			m_Now.On.reset();
	}

	// The pointer over the picture, with nothing held.
	void Point(const ModelWork& work)
	{
		std::vector<SplinePoint>& points = m_Now.Points;
		for (int i = 0; i < static_cast<int>(points.size()); i++)
		{
			const SplineKnot& knot = points[static_cast<size_t>(i)].Knot;
			if (work.IsNearPointer(Lifted(i)))
			{
				m_Hot = Part::Point;
				m_HotAt = i;
			}
			if (m_Now.Options.Kind != Curve::Handles || i != m_Picked || m_Hot != Part::None)
				continue;
			for (const Part part : {Part::In, Part::Out})
			{
				const dvec3& handle = part == Part::In ? knot.In : knot.Out;
				if (glm::length(handle) > 1e-6 && work.IsNearPointer(Lifted(i) + handle))
				{
					m_Hot = part;
					m_HotAt = i;
				}
			}
		}
		if (m_Hot == Part::None && !m_Now.HasEnded)
			m_Next = SpotAt(work);
		if (m_Hot == Part::Point && m_HotAt == 0 && !m_Now.HasEnded && points.size() > 2)
			m_Next = points[0];
		if (!work.IsPressed)
			return;
		m_PressedAt = ImGui::GetIO().MousePos;
		m_IsMoving = false;
		m_Before = points;
		m_BeforeOn = m_Now.On;
		if (m_Hot != Part::None)
		{
			m_Held = m_Hot;
			m_HeldAt = m_HotAt;
		}
		else if (m_Now.HasEnded)
			m_Picked = -1;
		else if (m_Next && !points.empty() && glm::length(m_Next->Knot.At - points.back().Knot.At) < 1e-6)
		{
			if (work.IsDoubleClicked)
				End(false);
		}
		else if (m_Next)
		{
			if (points.empty() && m_Now.Options.IsOnPlane)
				m_Now.On = m_Over;
			m_Next->Knot.Corner = m_Now.Options.Kind == Curve::Handles;
			points.push_back(*m_Next);
			m_Next.reset();
			m_Held = Part::Out;
			m_HeldAt = m_Picked = static_cast<int>(points.size()) - 1;
			m_IsFresh = true;
		}
	}

	void DragHeld(const ModelWork& work)
	{
		SplinePoint& point = m_Now.Points[static_cast<size_t>(m_HeldAt)];
		SplineKnot& knot = point.Knot;
		const ImVec2 pointer = ImGui::GetIO().MousePos;
		if (std::hypot(pointer.x - m_PressedAt.x, pointer.y - m_PressedAt.y) > Pixels(4))
			m_IsMoving = true;
		// Seen from the side without a perspective, what it lies on is a line: then it moves in the plane that one
		// looks at, and stays as deep as it is.
		const bool isAside = !m_Now.Options.IsOnPlane && SquareTo(knot.At, point.Up).IsEdgeOn(work);
		const Sheet on = isAside ? SheetOn({knot.At, -work.Way}) : SquareTo(knot.At, point.Up);
		const std::optional<dvec2> under = on.UnderPointer(work);
		if (m_IsMoving && m_Held == Part::Point)
		{
			m_Picked = m_HeldAt;
			if (isAside && under)
				knot.At = on.Place(Snapped(*under, GridStep(work)));
			else if (!isAside)
				if (const std::optional<SplinePoint> spot = SpotAt(work))
				{
					knot.At = spot->Knot.At;
					point.Up = spot->Up;
				}
		}
		else if (m_IsMoving && under && (!m_IsFresh || m_Now.Options.Kind == Curve::Handles))
		{
			// A handle, on the plane the point lies on. The other one goes along unless Shift is held.
			const dvec3 to = on.Place(*under) - knot.At;
			(m_Held == Part::In ? knot.In : knot.Out) = to;
			knot.Corner = work.HasShift() && !m_IsFresh;
			if (!knot.Corner)
				(m_Held == Part::In ? knot.Out : knot.In) = -to;
		}
		if (work.IsHeld)
			return;
		const bool isClick = !m_IsMoving && !m_IsFresh;
		m_Held = Part::None;
		m_IsFresh = false;
		if (!isClick)
			return;
		m_Picked = m_HeldAt;
		if (m_HeldAt == 0 && m_Now.Points.size() > 2)
			End(true);
		else if (m_HeldAt + 1 == static_cast<int>(m_Now.Points.size()))
			End(false);
	}

	// Where a click would put a point.
	std::optional<SplinePoint> SpotAt(const ModelWork& work)
	{
		const double step = GridStep(work);
		const auto on = [&](const Sheet& sheet, const dvec2& at)
		{ return SplinePoint{{.At = sheet.Place(Snapped(at, step))}, sheet.Up}; };
		if (m_Now.On)
		{
			const std::optional<dvec2> at = m_Now.On->UnderPointer(work);
			return at ? std::optional(on(*m_Now.On, *at)) : std::nullopt;
		}
		const std::optional<UnderPointer> under = FindUnderPointer(work);
		if (!under)
			return {};
		m_Over = under->On;
		if (m_Now.Options.IsOnPlane)
			return on(m_Over, m_Over.Flat(under->At));
		// On the grid of the two axes of the world that the surface lies along most; the third follows from the
		// surface.
		SplinePoint point{{.At = under->At}, m_Over.Up};
		if (step <= 0)
			return point;
		const dvec3 to =
			m_Over.Place(Snapped(m_Over.Flat(under->At), step), glm::dot(under->At - m_Over.At, m_Over.Up));
		const std::optional<ModelWork::Spot> spot = work.SurfaceOn(to + m_Over.Up, -m_Over.Up);
		point.Knot.At = spot && std::abs(glm::dot(spot->At - to, m_Over.Up)) < 0.9 ? spot->At : to;
		return point;
	}

	// Another kind of curve: the smooth one runs roundly through all its points, and handles begin where they give the
	// line as it was.
	void TurnInto(Curve to, Curve before)
	{
		Spline line{.IsClosed = m_Now.IsClosed && m_Now.Points.size() > 2};
		for (const SplinePoint& point : m_Now.Points)
			line.Knots.push_back(point.Knot);
		if (before == Curve::Smooth)
			Smooth(line);
		for (size_t i = 0; i < line.Knots.size(); i++)
		{
			SplineKnot& knot = m_Now.Points[i].Knot;
			if (to == Curve::Handles)
			{
				knot = line.Knots[i];
				knot.Corner |= glm::length(knot.In) + glm::length(knot.Out) < 1e-6;
			}
			else if (to == Curve::Smooth)
				knot.Corner = false;
		}
	}
	void PullHandles(size_t i) // For a point that had none: as if it ran smoothly there.
	{
		Spline line = LineThrough(m_Now.Points, m_Now.IsClosed, nullptr);
		for (size_t k = 0; k < line.Knots.size(); k++)
			line.Knots[k].Corner = k != i;
		Smooth(line);
		m_Now.Points[i].Knot.In = line.Knots[i].In;
		m_Now.Points[i].Knot.Out = line.Knots[i].Out;
	}

	void ShowNext(Sketch& sketch) const // How it would go on.
	{
		std::vector<SplinePoint> points = m_Now.Points;
		const bool closes = m_Hot == Part::Point;
		if (!closes)
		{
			points.push_back(*m_Next);
			points.back().Knot.Corner = m_Now.Options.Kind == Curve::Handles;
		}
		const Spline line = LineThrough(points, closes, nullptr);
		const double last = static_cast<double>(PiecesOf(line)) - 1;
		std::vector<dvec3> piece;
		for (int i = 0; i <= 24; i++)
			piece.push_back(Along(line, last + i / 24.0));
		sketch.Line(piece, false, s_NextInk, 1.8f, 0.5f);
	}

	// The line through points. With `ground` it is laid on the surface between them too, where it has to follow it.
	Spline LineThrough(const std::vector<SplinePoint>& points, bool isClosed, const ModelWork* ground) const
	{
		const SplineOptions& options = m_Now.Options;
		Spline line{.IsClosed = isClosed && points.size() > 2};
		std::vector<dvec3> ups;
		for (const SplinePoint& point : points)
		{
			line.Knots.push_back(
				options.Kind == Curve::Straight ? SplineKnot{.At = point.Knot.At, .Corner = true} : point.Knot);
			ups.push_back(point.Up);
		}
		if (options.Kind == Curve::Smooth)
			Smooth(line);
		if (options.IsOnPlane)
			return line;
		if (ground)
		{
			for (size_t i = 0; i < line.Knots.size(); i++)
			{
				line.Knots[i].In = LaidFlat(line.Knots[i].In, ups[i]);
				line.Knots[i].Out = LaidFlat(line.Knots[i].Out, ups[i]);
			}
			for (int round = 0; round < 5 && LayDown(*ground, line, ups); round++)
				continue;
		}
		for (size_t i = 0; i < line.Knots.size(); i++)
			line.Knots[i].At += ups[i] * options.Above;
		return line;
	}
	// Cuts each piece whose middle is away from the surface in two there, and puts that point on it. False: none is.
	bool LayDown(const ModelWork& ground, Spline& line, std::vector<dvec3>& ups) const
	{
		const size_t count = line.Knots.size(), pieces = PiecesOf(line);
		Spline out{.IsClosed = line.IsClosed};
		std::vector<dvec3> outUps;
		bool hasCut = false;
		for (size_t i = 0; i < count; i++)
		{
			out.Knots.push_back(line.Knots[i]);
			outUps.push_back(ups[i]);
			SplineKnot& a = out.Knots.back();
			SplineKnot& b = line.Knots[(i + 1) % count];
			if (i >= pieces || glm::length(b.At - a.At) < 0.4 || out.Knots.size() > 400)
				continue;
			const dvec3 middle = Along(line, static_cast<double>(i) + 0.5),
						way = Direction(ups[i] + ups[(i + 1) % count]);
			const std::optional<ModelWork::Spot> spot = ground.SurfaceOn(middle + way * 1.5, -way);
			if (!spot || glm::length(spot->At - middle) < 0.02 || glm::length(spot->At - middle) > 3)
				continue;
			const dvec3 p0 = a.At, p1 = a.At + a.Out, p2 = b.At + b.In, p3 = b.At;
			const dvec3 q0 = (p0 + p1) * 0.5, q1 = (p1 + p2) * 0.5, q2 = (p2 + p3) * 0.5;
			const dvec3 r0 = (q0 + q1) * 0.5, r1 = (q1 + q2) * 0.5;
			SplineKnot knot{.At = spot->At, .Corner = m_Now.Options.Kind == Curve::Straight};
			if (!knot.Corner)
			{
				knot.In = LaidFlat(r0 - middle, spot->Normal);
				knot.Out = LaidFlat(r1 - middle, spot->Normal);
				a.Out = q0 - p0;
				b.In = q2 - p3;
				if (i + 1 == count) // The first one was already taken over.
					out.Knots[0].In = b.In;
			}
			out.Knots.push_back(knot);
			outUps.push_back(spot->Normal);
			hasCut = true;
		}
		line = std::move(out);
		ups = std::move(outUps);
		return hasCut;
	}

	Sheet m_Over; // Under the pointer.
	std::optional<SplinePoint> m_Next;
	Part m_Hot = Part::None, m_Held = Part::None;
	int m_HotAt = 0, m_HeldAt = 0;
	int m_Picked = -1; // The one whose handles and settings are shown.
	bool m_IsMoving = false;
	bool m_IsFresh = false; // The button that put it there is still down.
	ImVec2 m_PressedAt{};
	std::vector<SplinePoint> m_Before;
	std::optional<Sheet> m_BeforeOn;
	Spline m_Line;
	std::optional<SplineState> m_Made; // What the line was made from.
};

} // namespace

std::unique_ptr<ModelTool> MakeSplineTool(ModelWork& work)
{
	return std::make_unique<SplineTool>(work);
}

} // namespace Engine::Editor::Ui
