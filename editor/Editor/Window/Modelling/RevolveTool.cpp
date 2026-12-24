// Revolve Path and Revolve Spline: an outline that is drawn beside an axis, or the lines that are selected, turned
// round it.
#include "Editor/Window/Modelling/DrawParts.h"

#include <algorithm>
#include <cmath>

namespace Engine::Editor::Ui
{

namespace
{

using namespace Modelling;

constexpr double Within = 0.01; // Metres that a curve may be cut short by.
constexpr double Eighth = 0.7853981633974483;

struct TurnAxis
{
	dvec3 At{0.0}, Along{0, 1, 0};
	bool operator==(const TurnAxis&) const = default;
};

struct RevolveState
{
	ShapeLook Look;
	Drawing Drawn; // Of Revolve Path.
	std::optional<TurnAxis> Axis;
	RevolveOptions Options;
	// Before the first point its plane turns to the eye by itself: that is no change.
	bool operator==(const RevolveState& other) const
	{
		const bool areEmpty =
			Drawn.Points.empty() && other.Drawn.Points.empty() && Drawn.IsPlaced == other.Drawn.IsPlaced;
		return (areEmpty || Drawn == other.Drawn) && Look == other.Look && Axis == other.Axis &&
			   Options == other.Options;
	}
};

// Exactly along one of the world's axes, where it is almost.
dvec3 Straightened(dvec3 along)
{
	for (int i = 0; i < 3; i++)
		if (const double part = along[i]; std::abs(part) > 0.999999)
		{
			along = dvec3(0.0);
			along[i] = part > 0 ? 1 : -1;
		}
	return along;
}

class RevolveTool final : public DrawnTool<RevolveState>
{
public:
	RevolveTool(ModelWork& work, bool isOfLines)
		: m_IsOfLines(isOfLines)
	{
		m_Now.Options = work.Kept<RevolveOptions>();
		if (!isOfLines)
			return;
		m_Lines = SelectedLines(work);
		m_Now.Axis = BesideLines();
	}

	void DrawSettings(ModelWork&, SettingRows& rows) override
	{
		if (rows.Section(m_IsOfLines ? "Revolve Spline" : "Revolve Path"))
			DrawOptions(rows);
		if (!m_Now.Axis || !rows.Section("Axis"))
			return;
		static constexpr RowChoice s_Ways[] = {
			{"X", "Along the world's X"}, {"Y", "Upright"}, {"Z", "Along the world's Z"}};
		int way = -1;
		for (int i = 0; i < 3; i++)
			if (std::abs(m_Now.Axis->Along[i]) > 0.99999)
				way = i;
		if (rows.Choice("Direction", way, s_Ways, {.Note = "Or turn it with the gizmo"}))
		{
			m_Now.Axis->Along = dvec3(0.0);
			m_Now.Axis->Along[way] = 1;
		}
		rows.Place("Position", m_Now.Axis->At, {.Low = -1e6, .High = 1e6, .Unit = "m"});
	}
	uint8_t Parts() const override
	{
		return static_cast<uint8_t>(Painted | Pivoted | Faced | (m_IsOfLines ? 0 : Placed));
	}

	bool UseKeys(ModelWork&) override
	{
		Drawing& drawn = m_Now.Drawn;
		if (m_IsOfLines)
			return false;
		if (!drawn.HasEnded && m_Now.Axis && ImGui::IsKeyPressed(ImGuiKey_Backspace))
		{
			if (!drawn.Points.empty())
				drawn.Points.pop_back();
			else
				Clear();
			return true;
		}
		if (!ImGui::IsKeyPressed(ImGuiKey_Enter, false) && !ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))
			return false;
		// One point is no line yet: nothing to accept.
		return Pen::End(drawn, {}) || (!drawn.HasEnded && !drawn.Points.empty());
	}
	bool Escape(ModelWork&) override
	{
		if (m_Pen.Escape(m_Now.Drawn))
			return true;
		if (m_IsOfLines || m_Now.Drawn.HasEnded || !m_Now.Axis)
			return false;
		if (m_Now.Drawn.Points.empty())
			Clear();
		m_Now.Drawn.Points.clear();
		return true;
	}
	bool IsReady() const override { return m_Thing && (m_IsOfLines || m_Now.Drawn.Points.size() > 1); }
	bool IsWorthKeeping() const override { return !m_IsOfLines && m_Now.Axis; }
	ToolOutcome Finish(ModelWork& work) override
	{
		Build({}); // Without the piece to the pointer.
		return DrawnTool::Finish(work);
	}
	const char* Help() const override
	{
		if (m_IsOfLines)
			return "Move and turn the axis with the gizmo. Enter: accept, Esc: end";
		if (!m_Now.Axis)
			return "Click: where the axis stands. Then the outline is drawn beside it. Esc: end";
		if (m_Now.Drawn.HasEnded)
			return "Drag a point to move it, the gizmo to move the axis. Enter: accept, Esc: throw it away";
		return m_Now.Drawn.Points.empty()
				   ? "Click: where the outline begins, on the axis or beside it. Backspace: put the axis elsewhere"
				   : "Click: the next point. Double click or Enter: end it. On the first point: close it. Backspace: "
					 "one "
					 "back. Ctrl: without the grid. Esc: give it up";
	}
	void DrawOver(ModelWork& work, ImDrawList* list) override
	{
		if (m_Now.Axis && !m_IsOfLines)
			m_Pen.DrawOver(work, m_Now.Drawn, list);
		DrawnTool::DrawOver(work, list);
	}
	// While points are put there, mostly from the axis on, the gizmo would be in their way.
	ToolHandle* Handle() override { return m_Now.Axis && (m_IsOfLines || m_Now.Drawn.HasEnded) ? &m_Handle : nullptr; }

protected:
	bool Work(ModelWork& work) override
	{
		work.Kept<RevolveOptions>() = m_Now.Options;
		if (m_Now.Axis && !(m_Handle == m_Set)) // The gizmo has moved it.
		{
			m_Now.Axis->At = Clean(dvec3(m_Handle.Place.Position));
			m_Now.Axis->Along = Straightened(Direction(glm::dquat(m_Handle.Place.Rotation) * dvec3(0, 1, 0)));
		}
		Drawing& drawn = m_Now.Drawn;
		m_Foot.reset();
		if (!m_IsOfLines && !m_Now.Axis)
		{
			if (const std::optional<UnderPointer> under = work.IsFree ? FindUnderPointer(work) : std::nullopt)
			{
				const Sheet& on = under->On;
				m_Foot = TurnAxis{Clean(on.Place(Snapped(on.Flat(under->At), GridStep(work)))), UpwardFor(work)};
			}
			if (!m_Foot || !work.IsPressed)
				return true;
			m_Now.Axis = std::exchange(m_Foot, {});
			drawn.On = SheetFacing(work);
			drawn.IsPlaced = true;
		}
		else if (!m_IsOfLines)
		{
			if (drawn.Points.empty())
				drawn.On = SheetFacing(work);
			m_Pen.Use(work, drawn, {});
		}
		Build(drawn.HasEnded || drawn.Points.empty() ? std::nullopt : m_Pen.Next());
		if (!m_Handle.IsHeld)
			SetHandle();
		m_Set = m_Handle;
		return !m_Pen.IsBusy() && !m_Handle.IsHeld;
	}
	void See(ModelWork& work, Sketch& sketch) override
	{
		if (m_Foot)
		{
			sketch.Axis(m_Foot->At, m_Foot->Along);
			sketch.Cross(SquareTo({}, m_Foot->Along), m_Foot->At, 12);
		}
		if (m_Now.Axis)
		{
			sketch.Axis(m_Now.Axis->At, m_Now.Axis->Along);
			if (!m_IsOfLines)
				m_Pen.Show(work, m_Now.Drawn, sketch);
		}
		for (const SelectedLine& line : m_Lines)
			sketch.Line(LineOf(line.Line, Within), line.Line.IsClosed, s_DrawnInk, 2.2f, 0.5f);
	}
	void WhenTaken(ModelWork&) override
	{
		if (m_Now.Axis)
			SetHandle();
		m_Set = m_Handle; // That was not the gizmo.
	}
	const Sheet* DrawsOn() const override
	{
		return m_Now.Drawn.IsPlaced && (!m_Now.Drawn.HasEnded || m_Pen.IsBusy()) ? &m_Now.Drawn.On : nullptr;
	}

private:
	void DrawOptions(SettingRows& rows)
	{
		RevolveOptions& options = m_Now.Options;
		const double most = options.Rise != 0 ? 36000 : 360;
		rows.Number("Angle", options.Degrees,
			{.Low = -most,
				.High = most,
				.Step = 1,
				.Unit = "°",
				.Note = "How far it is turned. With a rise it may be more than once round",
				.Standard = 360});
		rows.Whole("Steps", options.Steps, {.Low = 3, .High = 1024, .Note = "For the whole angle", .Standard = 24});
		rows.Number("Start", options.Start,
			{.Low = -360,
				.High = 360,
				.Step = 1,
				.Unit = "°",
				.Note = "Where it begins, counted from the outline",
				.Standard = 0});
		if (rows.Number("Rise", options.Rise,
					{.Low = -1000,
						.High = 1000,
						.Unit = "m",
						.Note = "How far it goes along the axis in each turn: a screw",
						.Standard = 0})
				.IsDone &&
			options.Rise == 0)
			options.Degrees = std::clamp(options.Degrees, -360.0, 360.0);
		rows.Switch("Smooth", options.Smooth, {.Note = "Round between the steps, not faceted", .Standard = 1});
		rows.Number("Sharp Angle", options.Sharp,
			{.Low = 0,
				.High = 180,
				.Step = 1,
				.Unit = "°",
				.Note = "Corners of the outline that bend more than this stay sharp",
				.Standard = 30,
				.IsEnabled = options.Smooth});
		bool isShut = !options.IsOpen;
		if (rows.Switch("Close to Axis", isShut,
				{.Note = "The ends of an outline that does not reach the axis are joined to it\nOff: it stays an open "
						 "surface",
					.Standard = 1}))
			options.IsOpen = !isShut;
		rows.Switch("Caps", options.Caps,
			{.Note = "Closes both ends where it does not go all the way round",
				.Standard = 1,
				.IsEnabled = options.Rise != 0 || std::abs(options.Degrees) < 360});
	}

	void Clear() // The axis goes too.
	{
		m_Now.Axis.reset();
		m_Now.Drawn = {};
	}
	void SetHandle()
	{
		if (!m_Now.Axis)
			return;
		m_Handle.Place = SquareTo({}, m_Now.Axis->Along).PlaceOf(dvec3(0.0));
		m_Handle.Place.Position = vec3(m_Now.Axis->At);
	}

	// Upright. But where that points at the eye, as from straight above, there would be no plane beside it to draw on:
	// then it lies, along the axis of the world that goes up the screen.
	static dvec3 UpwardFor(const ModelWork& work)
	{
		if (!work.IsParallel() || std::abs(work.Way.y) < 0.99)
			return {0, 1, 0};
		const vec3 up = work.Seen.Eye.Rotation * vec3(0, 1, 0);
		return std::abs(up.x) > std::abs(up.z) ? dvec3(up.x > 0 ? 1 : -1, 0, 0) : dvec3(0, 0, up.z > 0 ? 1 : -1);
	}
	// The plane through the axis that is turned to the eye, by steps of 45 degrees.
	Sheet SheetFacing(const ModelWork& work) const
	{
		const TurnAxis& axis = *m_Now.Axis;
		const Sheet round = SquareTo({}, axis.Along);
		const dvec3 toEye = -work.WayTo(axis.At);
		const double angle =
			std::round(std::atan2(glm::dot(toEye, round.Ahead), glm::dot(toEye, round.Right)) / Eighth) * Eighth;
		Sheet sheet{.At = axis.At, .Ahead = axis.Along};
		sheet.Up = Clean(round.Right * std::cos(angle) + round.Ahead * std::sin(angle));
		sheet.Up = Direction(sheet.Up);
		sheet.Right = glm::cross(sheet.Ahead, sheet.Up);
		return sheet;
	}
	// Where an axis would be meant for lines that are selected: in their plane, at their edge, upright if they are.
	TurnAxis BesideLines() const
	{
		std::vector<dvec3> all;
		for (const SelectedLine& line : m_Lines) // As it is turned, or a bend would go over the axis.
			for (const dvec3& point : LineOf(line.Line, Within))
				all.push_back(point);
		if (all.empty())
			return {};
		Extent box;
		for (const dvec3& point : all)
			box.Add(point);
		const dvec3 size = box.Size();
		if (size.y < 0.1 * std::max(size.x, size.z)) // They lie.
			return {{box.Min.x, box.Middle().y, box.Max.z}, {0, 0, -1}};
		// At that end of its longest way, seen from above, that lies nearest to -X and the front.
		const dvec3 end = *std::ranges::min_element(all, {}, [](const dvec3& p) { return p.x - p.z; });
		return {{end.x, box.Min.y, end.z}, {0, 1, 0}};
	}

	void Build(const std::optional<dvec2>& next)
	{
		if (!m_Now.Axis)
			return m_Thing.reset();
		std::pair source{m_Now, next};
		if (m_Source == source)
			return;
		m_Source = std::move(source);
		m_Remark.clear();
		m_Thing.reset();
		const TurnAxis& axis = *m_Now.Axis;
		const auto turn = [&](std::span<const dvec3> outline, bool isClosed)
		{ return Revolve(outline, isClosed, axis.At, axis.Along, m_Now.Options, Making()); };
		std::optional<Result<Made>> made;
		if (!m_IsOfLines)
		{
			const Drawing& drawn = m_Now.Drawn;
			std::vector<dvec3> points;
			for (const dvec2& point : drawn.Points)
				points.push_back(drawn.On.Place(point));
			if (next) // While it is drawn, as far as it can be.
			{
				points.push_back(drawn.On.Place(*next));
				made = turn(points, drawn.IsClosed);
				points.pop_back();
			}
			if ((!made || !*made) && points.size() > 1)
				made = turn(points, drawn.IsClosed);
			if (!made || (points.size() < 2 && !*made))
				return;
		}
		else
		{
			Made all;
			std::string wrong;
			for (const SelectedLine& line : m_Lines)
			{
				Result<Made> one = turn(LineOf(line.Line, Within), line.Line.IsClosed);
				if (!one)
				{
					wrong = one.GetError().Message;
					continue;
				}
				Append(all.Mesh, one->Mesh);
				if (!one->Remark.empty())
					all.Remark = one->Remark;
			}
			if (!wrong.empty())
				all.Remark = Sentence(wrong);
			made = Result<Made>(std::move(all));
		}
		Sheet round = SquareTo({}, axis.Along);
		round.At = axis.At;
		if (*made)
			for (dvec3& point : (*made)->Mesh.Points)
				point = round.ToLocal(point);
		SetMesh(std::move(*made), round, "Revolved", dvec3(0.0));
	}

	bool m_IsOfLines;
	std::vector<SelectedLine> m_Lines;
	Pen m_Pen;
	std::optional<TurnAxis> m_Foot;                                        // Where it would be put.
	std::optional<std::pair<RevolveState, std::optional<dvec2>>> m_Source; // What the mesh was made from.
	ToolHandle m_Handle, m_Set;
};

} // namespace

std::unique_ptr<ModelTool> MakeRevolveTool(ModelWork& work, bool isOfLines)
{
	return std::make_unique<RevolveTool>(work, isOfLines);
}

} // namespace Engine::Editor::Ui
