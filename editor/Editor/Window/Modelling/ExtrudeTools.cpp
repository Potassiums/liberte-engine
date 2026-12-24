// Extrude Polygon and Extrude Path: an outline or a line is drawn on a plane and pulled up.
#include "Editor/Window/Modelling/DrawParts.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

using namespace Modelling;

constexpr double Tau = 6.283185307179586;

bool IsEnterPressed()
{
	return ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
}

// --- Extrude Polygon ---

enum class Shape : uint8_t
{
	Freehand,
	Rectangle,
	Rounded,
	Circle,
	Ring,
};
constexpr RowChoice s_Shapes[] = {{"Freehand", "Corner by corner"}, {"Rectangle", "From one corner to the other"},
	{"Rounded", "A rectangle with round corners"}, {"Circle", "From its middle"}, {"Ring", "A circle with a hole"}};

struct PolygonOptions // Stay from one to the next.
{
	Shape What = Shape::Freehand;
	double Height = 1, Corner = 0.5, Hole = 0.5;
	int Sides = 32;
	bool ByMouse = true;
	bool operator==(const PolygonOptions&) const = default;
};

enum class Stage : uint8_t
{
	Points,
	Second, // The radius of the corners or of the hole.
	Height,
	Done,
};

struct PolygonState
{
	ShapeLook Look;
	Drawing Drawn;
	PolygonOptions Options;
	Stage At = Stage::Points;
	bool operator==(const PolygonState&) const = default;
};

class PolygonTool final : public DrawnTool<PolygonState>
{
public:
	explicit PolygonTool(ModelWork& work) { m_Now.Options = work.Kept<PolygonOptions>(); }

	void DrawSettings(ModelWork&, SettingRows& rows) override
	{
		if (!rows.Section("Extrude Polygon"))
			return;
		PolygonOptions& options = m_Now.Options;
		const Shape before = options.What;
		if (rows.Choice("Shape", options.What, s_Shapes, {.Note = "What is drawn", .Standard = 0}) &&
			!m_Now.Drawn.Points.empty())
		{
			// Two points say as much of a circle as of a ring, but not of a rectangle.
			const auto kind = [](Shape shape) { return shape == Shape::Freehand ? 0 : shape < Shape::Circle ? 1 : 2; };
			if (kind(before) != kind(options.What))
			{
				m_Now.Drawn = {};
				m_Now.At = Stage::Points;
			}
			else if (m_Now.At != Stage::Points)
				m_Now.At = Stage::Done;
		}
		if (double height = Height();
			rows.Number("Height", height,
					{.Low = -1000,
						.High = 1000,
						.Unit = "m",
						.Note = "Below zero: downward. 0: only the surface",
						.Standard = 1})
				.IsChanged)
		{
			options.Height = height;
			if (m_Now.At == Stage::Height)
				m_Now.At = Stage::Done;
		}
		rows.Switch("Height by Mouse", options.ByMouse,
			{.Note = "After the outline the pointer pulls it up, and a click ends that\nOff: it gets the height that "
					 "stands here",
				.Standard = 1});
		DrawMeasures(rows);
	}
	uint8_t Parts() const override { return Painted | Placed | Pivoted | Faced; }

	bool UseKeys(ModelWork&) override
	{
		Drawing& drawn = m_Now.Drawn;
		if (m_Now.At == Stage::Points && !drawn.Points.empty() && ImGui::IsKeyPressed(ImGuiKey_Backspace))
		{
			drawn.Points.pop_back();
			drawn.IsPlaced = !drawn.Points.empty();
			return true;
		}
		if (!IsEnterPressed() || m_Now.At == Stage::Done)
			return false;
		if (m_Now.At != Stage::Points)
			Onward();
		else if (Pen::End(drawn, Rules()))
			WhenDrawn();
		return true;
	}
	bool Escape(ModelWork& work) override
	{
		if (m_IsPulling)
		{
			m_Now.Options.Height = m_Before;
			m_IsPulling = false;
			return true;
		}
		if (m_Pen.Escape(m_Now.Drawn) || TakeBack(work))
			return true;
		if (m_Now.At != Stage::Points || m_Now.Drawn.Points.empty())
			return false;
		m_Now.Drawn = {};
		return true;
	}
	bool IsWorthKeeping() const override { return !m_Now.Drawn.Points.empty(); }
	ToolOutcome Finish(ModelWork& work) override
	{
		while (m_Now.At == Stage::Second || m_Now.At == Stage::Height)
			Onward();
		Build(work);
		return DrawnTool::Finish(work);
	}
	const char* Help() const override
	{
		const Shape shape = m_Now.Options.What;
		switch (m_Now.At)
		{
		case Stage::Second:
			return shape == Shape::Ring
					   ? "Move: how large the hole is. Click: so. Ctrl: without the grid. Esc: back"
					   : "Move: how round the corners are. Click: so. Ctrl: without the grid. Esc: back";
		case Stage::Height:
			return "Move: how high it is. Click: so. Ctrl: without the grid. Esc: back to the outline";
		case Stage::Done:
			return "Drag a point to move it, the one on top for the height. Enter: accept, Esc: throw it away";
		default:
			break;
		}
		if (m_Now.Drawn.Points.empty())
			return shape >= Shape::Circle ? "Click: the middle. Ctrl+click: put the plane there first. Esc: end"
										  : "Click: the first corner. Ctrl+click: put the plane there first. Esc: end";
		if (shape != Shape::Freehand)
			return "Click: so large. Ctrl: without the grid. Backspace: back";
		return "Click: the next corner. On the first one, or Enter: close it. Backspace: one back. Ctrl: without the "
			   "grid. Esc: give it up";
	}
	void DrawOver(ModelWork& work, ImDrawList* list) override
	{
		const PolygonOptions& options = m_Now.Options;
		const std::vector<dvec2>& points = m_Now.Drawn.Points;
		const bool isFreehand = options.What == Shape::Freehand;
		if (m_Now.At != Stage::Height)
			m_Pen.DrawOver(work, m_Now.Drawn, list, isFreehand);
		if (m_Now.At == Stage::Height)
			DrawReading(work, list, MetresText(Height()));
		else if (m_Now.At == Stage::Second)
			DrawReading(
				work, list, "Radius " + MetresText(options.What == Shape::Ring ? options.Hole : options.Corner));
		else if (m_IsPulling)
			DrawReading(work, list, MetresText(options.Height));
		else if (!isFreehand && !points.empty() && (m_Next || m_Pen.IsBusy()))
		{
			const dvec2 size = glm::abs((points.size() > 1 ? points[1] : *m_Next) - points[0]);
			DrawReading(work, list,
				options.What < Shape::Circle ? std::format("{} × {}", MetresText(size.x), MetresText(size.y))
											 : "Radius " + MetresText(glm::length(size)));
		}
		if (m_Now.At == Stage::Done && m_Thing)
			if (const std::optional<ImVec2> at = work.OnScreen(Top()))
				DrawPoint(list, *at, m_IsPulling || work.IsNearPointer(Top()), "Height");
		DrawnTool::DrawOver(work, list);
	}

protected:
	bool Work(ModelWork& work) override
	{
		Drawing& drawn = m_Now.Drawn;
		PolygonOptions& options = m_Now.Options;
		const bool isOver = work.IsFree && work.IsOver, isPressed = isOver && work.IsPressed;
		const std::optional<dvec2> at = drawn.IsPlaced ? drawn.On.UnderPointer(work) : std::nullopt;
		m_Next.reset();
		if (m_Now.At == Stage::Done && Pull(work, isPressed))
		{
			Build(work);
			return false;
		}
		if (m_Now.At == Stage::Points || m_Now.At == Stage::Done)
		{
			if (m_Pen.Use(work, drawn, Rules()))
				WhenDrawn();
			m_Next = m_Pen.Next();
		}
		else if (m_Now.At == Stage::Second && at)
		{
			const bool isRing = options.What == Shape::Ring;
			const dvec2 fromCorner = glm::abs(*at - drawn.Points[1]);
			const double radius = isRing ? glm::length(*at - drawn.Points[0]) : std::max(fromCorner.x, fromCorner.y);
			if (isOver)
				(isRing ? options.Hole : options.Corner) =
					std::clamp(Snapped(radius, GridStep(work) / 2), 0.01, MostSecond() * (isRing ? 0.98 : 1));
			if (isPressed)
				Onward();
		}
		else if (m_Now.At == Stage::Height)
		{
			if (std::exchange(m_IsAnew, false))
				m_Anchor = at.value_or(Middle());
			if (!work.IsOver) // On the way to Accept or to the panel: as high as the last one.
				m_Live = options.Height;
			else if (const std::optional<double> height = drawn.On.HeightAt(m_Anchor, work); height && isOver)
				m_Live = Snapped(*height, GridStep(work));
			if (isPressed)
				Onward();
		}
		Build(work);
		work.Kept<PolygonOptions>() = options;
		return !m_Pen.IsBusy() && (m_Now.At == Stage::Points || m_Now.At == Stage::Done);
	}

	void See(ModelWork& work, Sketch& sketch) override
	{
		const Drawing& drawn = m_Now.Drawn;
		const bool isFreehand = m_Now.Options.What == Shape::Freehand;
		m_Pen.Show(work, drawn, sketch, isFreehand && m_Now.At == Stage::Points);
		if (m_Now.At == Stage::Points)
		{
			sketch.Mesh(m_Flat, m_Pen.SheetOf(drawn), IM_COL32(46, 134, 236, 60));
			if (isFreehand)
				return;
		}
		const double height = m_Now.At == Stage::Done || m_Now.At == Stage::Height ? Height() : 0;
		const Sheet& on = m_Pen.SheetOf(drawn);
		const auto show = [&](const std::vector<dvec2>& ring)
		{
			std::vector<dvec3> top, foot;
			for (const dvec2& point : ring)
			{
				top.push_back(on.Place(point, height));
				foot.push_back(on.Place(point));
			}
			sketch.Line(top, true, s_DrawnInk, 2, 0.4f);
			if (height != 0)
				sketch.Line(foot, true, s_DrawnInk, 1.6f, 0.3f);
		};
		show(m_Outline.Points);
		for (const std::vector<dvec2>& hole : m_Outline.Holes)
			show(hole);
		if (m_Now.At == Stage::Height)
			sketch.Line(on.Place(m_Anchor), on.Place(m_Anchor, Height()), s_NextInk, 1.8f, 0.6f);
	}
	void WhenTaken(ModelWork& work) override
	{
		m_IsPulling = false;
		Build(work);
	}
	const Sheet* DrawsOn() const override
	{
		const bool isDrawn = m_Now.At == Stage::Points || m_Now.At == Stage::Second || m_Pen.IsBusy();
		return m_Now.Drawn.IsPlaced && isDrawn ? &m_Now.Drawn.On : nullptr;
	}

private:
	Pen::Rules Rules() const
	{
		if (m_Now.Options.What == Shape::Freehand)
			return {.Least = 3, .AlwaysCloses = true};
		return {.Least = 2, .Most = 2, .Closes = false, .IsRound = m_Now.Options.What >= Shape::Circle};
	}

	void DrawMeasures(SettingRows& rows)
	{
		PolygonOptions& options = m_Now.Options;
		std::vector<dvec2>& points = m_Now.Drawn.Points;
		if (points.size() == 2 && (options.What == Shape::Rectangle || options.What == Shape::Rounded))
			for (const int axis : {0, 1})
			{
				const double from = points[0][axis];
				double size = std::abs(points[1][axis] - from);
				if (rows.Number(axis == 0 ? "Width" : "Depth", size, {.Low = 0.01, .High = 1000, .Unit = "m"})
						.IsChanged)
					points[1][axis] = from + (points[1][axis] < from ? -size : size);
			}
		else if (points.size() == 2 && options.What >= Shape::Circle)
		{
			double radius = glm::length(points[1] - points[0]);
			if (rows.Number("Radius", radius, {.Low = 0.01, .High = 1000, .Unit = "m"}).IsChanged)
				points[1] = points[0] + dvec2(radius, 0);
		}
		if (options.What == Shape::Rounded)
			rows.Number("Corner Radius", options.Corner,
				{.Low = 0.01, .High = 1000, .Unit = "m", .Note = "At most half the shorter side", .Standard = 0.5});
		if (options.What == Shape::Ring)
			rows.Number("Hole Radius", options.Hole, {.Low = 0.01, .High = 1000, .Unit = "m", .Standard = 0.5});
		if (options.What >= Shape::Rounded)
			rows.Whole("Sides", options.Sides, {.Low = 3, .High = 256, .Note = "Of a whole circle", .Standard = 32});
	}

	void WhenDrawn() // The outline is there: what is measured next.
	{
		const Shape shape = m_Now.Options.What;
		m_Now.At = shape == Shape::Rounded || shape == Shape::Ring ? Stage::Second
				   : m_Now.Options.ByMouse                         ? Stage::Height
																   : Stage::Done;
		m_Live = 0;
		m_IsAnew = true;
	}
	void Onward()
	{
		if (m_Now.At == Stage::Second)
		{
			m_Now.At = m_Now.Options.ByMouse ? Stage::Height : Stage::Done;
			m_Live = 0;
			return;
		}
		if (m_Live != 0) // A click at once: as high as the last one.
			m_Now.Options.Height = m_Live;
		m_Now.At = Stage::Done;
	}
	double Height() const { return m_Now.At == Stage::Height ? m_Live : m_Now.Options.Height; }
	double MostSecond() const // As large as the corners or the hole can be.
	{
		const std::vector<dvec2>& points = m_Now.Drawn.Points;
		if (points.size() < 2)
			return 1;
		const dvec2 size = glm::abs(points[1] - points[0]);
		return std::max(0.02, m_Now.Options.What == Shape::Ring ? glm::length(size) : std::min(size.x, size.y) / 2);
	}
	dvec2 Middle() const
	{
		dvec2 middle{0.0};
		for (const dvec2& point : m_Outline.Points)
			middle += point / static_cast<double>(m_Outline.Points.size());
		return middle;
	}
	dvec3 Top() const { return m_Now.Drawn.On.Place(Middle(), m_Now.Options.Height); }

	// The point on top is dragged up and down.
	bool Pull(const ModelWork& work, bool isPressed)
	{
		const Sheet& on = m_Now.Drawn.On;
		double& height = m_Now.Options.Height;
		if (isPressed && m_Thing && work.IsNearPointer(Top()))
		{
			m_IsPulling = true;
			m_Before = height;
			m_Anchor = Middle();
			m_Offset = m_Before - on.HeightAt(m_Anchor, work).value_or(m_Before);
		}
		if (!m_IsPulling)
			return false;
		if (const std::optional<double> at = on.HeightAt(m_Anchor, work))
			height = Snapped(*at + m_Offset, GridStep(work));
		m_IsPulling = work.IsHeld;
		return m_IsPulling;
	}

	static void AddArc(std::vector<dvec2>& to, const dvec2& middle, double radius, double from, double turn, int steps)
	{
		for (int i = 0; i <= steps; i++)
		{
			const double angle = from + turn * i / steps;
			const dvec2 point = middle + dvec2(std::cos(angle), std::sin(angle)) * radius;
			if (to.empty() || glm::length(point - to.back()) > 1e-5) // Two corners that meet share a point.
				to.push_back(point);
		}
		if (to.size() > 1 && glm::length(to.front() - to.back()) <= 1e-5)
			to.pop_back();
	}
	Outline OutlineNow() const
	{
		const PolygonOptions& options = m_Now.Options;
		std::vector<dvec2> points = m_Now.Drawn.Points;
		if (m_Next && !m_Now.Drawn.HasEnded && !points.empty())
			points.push_back(*m_Next);
		if (options.What == Shape::Freehand)
		{
			if (points.size() > 1 && points.back() == points.front())
				points.pop_back();
			return {.Points = std::move(points)};
		}
		if (points.size() < 2)
			return {};
		Outline outline{.Round = options.Sides > 8 ? 46.0 : 0.0};
		const bool hasSecond = m_Now.At != Stage::Points;
		if (options.What < Shape::Circle)
		{
			const dvec2 low = glm::min(points[0], points[1]), high = glm::max(points[0], points[1]), size = high - low;
			const double radius = options.What == Shape::Rounded && hasSecond
									  ? std::min(options.Corner, std::min(size.x, size.y) / 2)
									  : 0;
			if (radius <= 1e-4)
				return {.Points = {low, {high.x, low.y}, high, {low.x, high.y}}};
			const dvec2 middles[] = {
				high - radius, {low.x + radius, high.y - radius}, low + radius, {high.x - radius, low.y + radius}};
			for (int corner = 0; corner < 4; corner++)
				AddArc(
					outline.Points, middles[corner], radius, corner * Tau / 4, Tau / 4, std::max(1, options.Sides / 4));
			return outline;
		}
		const double radius = glm::length(points[1] - points[0]);
		AddArc(outline.Points, points[0], radius, 0, Tau, options.Sides);
		if (options.What == Shape::Ring && hasSecond)
			AddArc(
				outline.Holes.emplace_back(), points[0], std::min(options.Hole, radius * 0.98), 0, Tau, options.Sides);
		return outline;
	}

	void Build(const ModelWork& work)
	{
		m_Outline = OutlineNow();
		const Source source{m_Now, m_Next, Height()};
		if (m_Source == source)
			return;
		m_Source = source;
		m_Remark.clear();
		m_Flat = {};
		m_Thing.reset();
		if (m_Now.At == Stage::Points)
		{
			if (m_Outline.Points.size() > 2)
				if (Result<Made> flat = Extrude(m_Outline, 0, {}))
					m_Flat = std::move(flat->Mesh);
			return;
		}
		Result<Made> made = Extrude(m_Outline, Height(), Making());
		const Sheet on = made && Height() == 0 ? LaidOn(work, m_Now.Drawn.On, made->Mesh) : m_Now.Drawn.On;
		SetMesh(std::move(made), on, "Polygon");
	}

	Pen m_Pen;
	std::optional<dvec2> m_Next;
	dvec2 m_Anchor{0.0}; // Over which the height is pulled.
	double m_Live = 0, m_Before = 0, m_Offset = 0;
	bool m_IsPulling = false;
	bool m_IsAnew = false; // The anchor is still to be put under the pointer.
	Outline m_Outline;
	EditMesh m_Flat; // While it is drawn.
	struct Source    // What the mesh was made from.
	{
		PolygonState State;
		std::optional<dvec2> Next;
		double Height = 0;
		bool operator==(const Source&) const = default;
	};
	std::optional<Source> m_Source;
};

// --- Extrude Path ---

constexpr RowChoice s_Sides[] = {{"Middle", "The line runs in its middle"},
	{"Left", "It stands at the left of the line"}, {"Right", "It stands at the right of the line"}};
constexpr RowChoice s_Corners[] = {
	{"Sharp", "Corners with an edge"}, {"Round", "Round the corners"}, {"Cut", "Straight across the corners"}};

struct PathState
{
	ShapeLook Look;
	Drawing Drawn;
	PathOptions Options;
	bool operator==(const PathState&) const = default;
};

class PathTool final : public DrawnTool<PathState>
{
public:
	explicit PathTool(ModelWork& work) { m_Now.Options = work.Kept<PathOptions>(); }

	void DrawSettings(ModelWork&, SettingRows& rows) override
	{
		if (!rows.Section("Extrude Path"))
			return;
		PathOptions& options = m_Now.Options;
		Drawing& drawn = m_Now.Drawn;
		rows.Number("Width", options.Width, {.Low = 0.01, .High = 1000, .Unit = "m", .Standard = 0.2});
		rows.Number("Height", options.Height,
			{.Low = 0, .High = 1000, .Unit = "m", .Note = "0: only a flat ribbon", .Standard = 3});
		rows.Choice(
			"Side", options.Side, s_Sides, {.Note = "Where it stands beside the line that is drawn", .Standard = 0});
		rows.Choice("Corners", options.Corners, s_Corners, {.Standard = 0});
		if (options.Corners != PathCorners::Sharp)
			rows.Number("Corner Radius", options.Radius,
				{.Low = 0.01,
					.High = 1000,
					.Unit = "m",
					.Note = "Less where the pieces beside a corner are too short for it",
					.Standard = 0.5});
		rows.Switch("Closed", drawn.IsClosed,
			{.Note = "Its end is joined to its beginning", .IsEnabled = drawn.Points.size() > 2});
		rows.Number("Rise", options.Rise,
			{.Low = -1000,
				.High = 1000,
				.Unit = "m",
				.Note = "How much higher it ends than it begins: a ramp",
				.Standard = 0,
				.IsEnabled = !drawn.IsClosed});
	}
	uint8_t Parts() const override { return Painted | Placed | Pivoted | Faced; }

	bool UseKeys(ModelWork&) override
	{
		Drawing& drawn = m_Now.Drawn;
		if (!drawn.HasEnded && !drawn.Points.empty() && ImGui::IsKeyPressed(ImGuiKey_Backspace))
		{
			drawn.Points.pop_back();
			drawn.IsPlaced = !drawn.Points.empty();
			return true;
		}
		// One point is no line yet: nothing to accept.
		return IsEnterPressed() && (Pen::End(drawn, {}) || (!drawn.HasEnded && !drawn.Points.empty()));
	}
	bool Escape(ModelWork&) override
	{
		if (m_Pen.Escape(m_Now.Drawn))
			return true;
		if (m_Now.Drawn.HasEnded || m_Now.Drawn.Points.empty())
			return false;
		m_Now.Drawn = {};
		return true;
	}
	bool IsReady() const override { return m_Thing && m_Now.Drawn.Points.size() > 1; }
	bool IsWorthKeeping() const override { return !m_Now.Drawn.Points.empty(); }
	ToolOutcome Finish(ModelWork& work) override
	{
		Build(work, {}); // Without the piece to the pointer.
		return DrawnTool::Finish(work);
	}
	const char* Help() const override
	{
		if (m_Now.Drawn.HasEnded)
			return "Drag a point to move it. Enter: accept, Esc: throw it away";
		return m_Now.Drawn.Points.empty() ? "Click: where it begins. Ctrl+click: put the plane there first. Esc: end"
										  : "Click: the next point. Double click or Enter: end it. On the first point: "
											"close it. Backspace: one "
											"back. Ctrl: without the grid. Esc: give it up";
	}
	void DrawOver(ModelWork& work, ImDrawList* list) override
	{
		m_Pen.DrawOver(work, m_Now.Drawn, list);
		DrawnTool::DrawOver(work, list);
	}

protected:
	bool Work(ModelWork& work) override
	{
		m_Pen.Use(work, m_Now.Drawn, {});
		work.Kept<PathOptions>() = m_Now.Options;
		Build(work, m_Now.Drawn.HasEnded || m_Now.Drawn.Points.empty() ? std::nullopt : m_Pen.Next());
		return !m_Pen.IsBusy();
	}
	void See(ModelWork& work, Sketch& sketch) override { m_Pen.Show(work, m_Now.Drawn, sketch); }
	const Sheet* DrawsOn() const override
	{
		return m_Now.Drawn.IsPlaced && (!m_Now.Drawn.HasEnded || m_Pen.IsBusy()) ? &m_Now.Drawn.On : nullptr;
	}

private:
	void Build(const ModelWork& work, const std::optional<dvec2>& next)
	{
		std::pair source{m_Now, next};
		if (m_Source == source)
			return;
		m_Source = std::move(source);
		PathOptions options = m_Now.Options;
		options.IsClosed = m_Now.Drawn.IsClosed;
		std::vector<dvec2> points = m_Now.Drawn.Points;
		m_Remark.clear();
		m_Thing.reset();
		std::optional<Result<Made>> made;
		if (next) // While it is drawn, as far as it can be.
		{
			points.push_back(*next);
			made = ExtrudePath(points, options, Making());
			points.pop_back();
		}
		if ((!made || !*made) && points.size() > 1)
			made = ExtrudePath(points, options, Making());
		if (!made || (points.size() < 2 && !*made))
			return;
		const Sheet on = *made && options.Height == 0 ? LaidOn(work, m_Now.Drawn.On, (*made)->Mesh) : m_Now.Drawn.On;
		SetMesh(std::move(*made), on, "Path");
	}

	Pen m_Pen;
	std::optional<std::pair<PathState, std::optional<dvec2>>> m_Source; // What the mesh was made from.
};

} // namespace

std::unique_ptr<ModelTool> MakePolygonTool(ModelWork& work)
{
	return std::make_unique<PolygonTool>(work);
}

std::unique_ptr<ModelTool> MakePathTool(ModelWork& work)
{
	return std::make_unique<PathTool>(work);
}

} // namespace Engine::Editor::Ui
