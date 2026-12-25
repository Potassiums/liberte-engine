// CubeGrid: cells of a grid are chosen on whatever is there and pulled out or pushed in, and what comes of it is a
// mesh.
#include "Editor/Modelling/GridPlace.h"
#include "Editor/Window/ItemBook.h"
#include "Editor/Window/Modelling/DrawParts.h"
#include "Engine/World/Transform.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <map>

namespace Engine::Editor::Ui
{

namespace
{

using namespace Modelling;

struct CubeBody // Never changed once it is made: a change is another one.
{
	Shared<EditMesh> Mesh; // In the world's metres.
	std::vector<AssetId> Materials;
};
using BodyPtr = std::shared_ptr<const CubeBody>;

struct CubeOptions // Stay as long as the editor runs.
{
	bool ShowsGrid = true, ShowsGizmo = false;
	int Blocks = 1; // Cells to a step.
	bool IsCrosswise = false, KeepsSides = true;
	bool HitsOthers = true, HitsPlaneIfCloser = false;
	Facing Side = Facing::OutByFace;
	double Tolerance = 0.01;
	Grid Sizes; // Only those count of it.
};

constexpr int64_t s_Farthest = 512; // Cells that are chosen or pulled at once, each way.

std::array<int64_t, 4> Alike(int64_t steps)
{
	return {steps, steps, steps, steps};
}

struct CubeState
{
	ShapeLook Look;
	BodyPtr Body;
	Grid Lattice, Footing;            // Footing: what its first cubes were made on. The mesh is turned as that is.
	std::optional<CellChoice> Choice; // The chosen cells.
	bool IsPlaced = false; // The grid stays where it is. Else it comes to the first surface something is built on.
	// In the corner mode: which of them are chosen, a bit each, how many steps each went, and the metres of a step.
	bool HasCorners = false;
	uint8_t Marked = 0;
	std::array<int64_t, 4> High{};
	double Step = 1;
	bool operator==(const CubeState&) const = default;

	bool IsPulled() const { return High != Alike(0); }
	Grid ChoiceGrid() const { return Choice->On(Lattice); } // What the choice is counted in.
	std::array<double, 4> Tops() const
	{
		return {double(High[0]) * Step, double(High[1]) * Step, double(High[2]) * Step, double(High[3]) * Step};
	}
	dvec3 Corner(size_t i) const
	{
		const Grid on = ChoiceGrid();
		return CornersOf(on, Choice->Cells)[i] + NormalOf(on, Choice->Cells) * Tops()[i];
	}
	void Build(BodyPtr body)
	{
		if (Body->Mesh->IsEmpty())
			Footing = Lattice;
		Body = std::move(body);
	}
};

dmat4 MatrixOf(const Grid& grid) // Its axes and its origin.
{
	return {dvec4(grid.Axis(0), 0), dvec4(grid.Axis(1), 0), dvec4(grid.Axis(2), 0), dvec4(grid.At, 1)};
}

Placement PlaceOf(const Grid& grid)
{
	const std::array<double, 4>& turn = grid.Turn;
	return {vec3(grid.At), quat(glm::dquat(turn[3], turn[0], turn[1], turn[2]))};
}

std::string LengthText(double metres) // "3.125 cm", "50 cm", "2 m"
{
	const bool isLarge = std::abs(metres) >= 0.99995;
	std::string text = std::format("{:.3f}", isLarge ? metres : metres * 100);
	text.erase(text.find_last_not_of('0') + 1);
	if (text.back() == '.')
		text.pop_back();
	return text + (isLarge ? " m" : " cm");
}

double Hundredths(double x)
{
	return std::round(x * 100) / 100;
}

// Width and height, as one says it of a door; of a floor what goes along x, then z. `times`: the grid's cells that one
// of the patch's is.
std::string SizeText(const Patch& cells, double times)
{
	double width = Hundredths(double(cells.Hi[0] - cells.Lo[0]) * times),
		   height = Hundredths(double(cells.Hi[1] - cells.Lo[1]) * times);
	if (cells.Axis != 2)
		std::swap(width, height);
	return std::format("{} × {}", width, height);
}

// --- what is seen in the scene ---

constexpr ImU32 s_Edge = IM_COL32(196, 224, 255, 255);

ImU32 White(float alpha)
{
	return IM_COL32(255, 255, 255, static_cast<int>(alpha * 255));
}

// How fine the grid is drawn where a cell takes so many points of the screen.
struct Fineness
{
	int64_t Step = 1; // Every so many cells there is a line.
	float Strength = 1;

	static Fineness Of(const Grid& grid, double points)
	{
		const int64_t major = grid.IsDoubling ? 8 : 10;
		Fineness fine;
		for (; points < 5 && fine.Step < 1'000'000; points *= double(major))
			fine.Step *= major;
		fine.Strength = static_cast<float>(std::clamp((points - 4) * 0.1, 0.125, 1.0));
		return fine;
	}
};

dvec3 At(const Grid& grid, const Patch& on, double u, double v)
{
	dvec3 cells{0.0};
	cells[on.Axis] = double(on.Plane);
	cells[(on.Axis + 1) % 3] = u;
	cells[(on.Axis + 2) % 3] = v;
	return grid.ToWorld(cells);
}

int64_t Below(int64_t a, int64_t step)
{
	return (a >= 0 ? a / step : -((-a + step - 1) / step)) * step;
}
int64_t Above(int64_t a, int64_t step)
{
	return -Below(-a, step);
}

// The grid round these cells, fading out. Not within them if they are drawn by themselves.
void SketchGrid(Sketch& sketch, const Grid& grid, const Patch& cells, const Fineness& fine, bool isFilled)
{
	constexpr int Reach = 10; // Lines that it goes on for.
	const int64_t major = fine.Step * (grid.IsDoubling ? 8 : 10), reach = Reach * fine.Step;
	for (size_t across = 0; across < 2; across++)
		for (int64_t k = Below(cells.Lo[across] - reach, fine.Step); k <= cells.Hi[across] + reach; k += fine.Step)
		{
			const size_t along = 1 - across;
			const int64_t low = Below(cells.Lo[along], fine.Step), high = Above(cells.Hi[along], fine.Step);
			const double beside = double(std::max({cells.Lo[across] - k, k - cells.Hi[across], int64_t(0)}));
			const float strong = k % major ? 0.38f * fine.Strength : 0.7f;
			const auto piece = [&](int64_t from, int64_t to, double before)
			{
				const double off = std::hypot(beside, before) / double(reach + fine.Step);
				const float alpha = strong * float(1 - off) * float(1 - off * off);
				if (off >= 1 || alpha < 0.012f)
					return;
				const auto at = [&](int64_t a)
				{ return across == 0 ? At(grid, cells, double(k), double(a)) : At(grid, cells, double(a), double(k)); };
				sketch.Line(at(from), at(to), White(alpha), k % major ? 1.0f : 1.4f, 0.16f);
			};
			if (beside > 0 || !isFilled)
				piece(low, high, 0);
			for (int64_t i = 0; i < Reach; i++)
			{
				const double before = (double(i) + 0.5) * double(fine.Step);
				piece(low - (i + 1) * fine.Step, low - i * fine.Step, before);
				piece(high + i * fine.Step, high + (i + 1) * fine.Step, before);
			}
		}
}

// `step`: a line every so many of these cells. `arrow`: metres, along the way they look.
void SketchChosen(Sketch& sketch, const Grid& grid, const Patch& cells, int64_t step, double arrow)
{
	const std::array<dvec3, 4> corners = CornersOf(grid, cells);
	sketch.Face(corners, Fade(s_Colors.Accent, 0.6f), 0.4f);
	const ImU32 inner = Fade(s_DrawnInk, 0.6f);
	for (int64_t u = Above(cells.Lo[0] + 1, step); u < cells.Hi[0]; u += step)
		sketch.Line(At(grid, cells, double(u), double(cells.Lo[1])), At(grid, cells, double(u), double(cells.Hi[1])),
			inner, 1, 0.25f);
	for (int64_t v = Above(cells.Lo[1] + 1, step); v < cells.Hi[1]; v += step)
		sketch.Line(At(grid, cells, double(cells.Lo[0]), double(v)), At(grid, cells, double(cells.Hi[0]), double(v)),
			inner, 1, 0.25f);
	sketch.Line(corners, true, s_Edge, 2.4f, 0.65f);
	// Which way it looks.
	const dvec3 way = NormalOf(grid, cells), middle = (corners[0] + corners[2]) * 0.5, tip = middle + way * arrow;
	sketch.Line(middle, tip, s_Edge, 2.4f, 0.65f);
	for (int i = 1; i < 3; i++)
		for (const double side : {-1.0, 1.0})
			sketch.Line(tip, tip - way * (arrow * 0.26) + grid.Axis((cells.Axis + i) % 3) * (side * arrow * 0.15),
				s_Edge, 2.4f, 0.65f);
}

// The corners where they have been pulled to.
void SketchCorners(Sketch& sketch, const CubeState& state, bool isCrosswise)
{
	const std::array<dvec3, 4> base = CornersOf(state.ChoiceGrid(), state.Choice->Cells);
	const std::array<int64_t, 4>& high = state.High;
	std::array<dvec3, 4> top;
	for (size_t i = 0; i < 4; i++)
		top[i] = state.Corner(i);
	const size_t fold = isCrosswise ? 1 : 0;
	for (const size_t i : {fold, fold + 2})
		sketch.Face({top[i], top[(i + 1) % 4], top[(i + 2) % 4], top[(i + 2) % 4]}, Fade(s_Colors.Accent, 0.6f), 0.4f);
	if (high[0] + high[2] != high[1] + high[3]) // They do not lie in one plane.
		sketch.Line(top[fold], top[fold + 2], Fade(s_Edge, 0.7f), 1.4f, 0.3f);
	sketch.Line(top, true, s_Edge, 2.4f, 0.65f);
	for (size_t i = 0; i < 4; i++)
	{
		if (high[i] != 0 || high[(i + 1) % 4] != 0)
			sketch.Line(base[i], base[(i + 1) % 4], Fade(s_Edge, 0.55f), 1.2f, 0.35f);
		if (high[i] != 0)
			sketch.Line(base[i], top[i], Fade(s_Edge, 0.55f), 1.2f, 0.35f);
	}
}

// --- the tool ---

class CubeGridTool final : public SteppedTool<CubeState>
{
public:
	explicit CubeGridTool(ModelWork& work)
		: m_Options(work.Kept<CubeOptions>())
	{
		Start(work, FindCubeGridThing(work.Shared), false);
	}

	void DrawSettings(ModelWork& work, SettingRows& rows) override;
	void DrawOver(ModelWork& work, ImDrawList* list) override;
	uint8_t Parts() const override { return Painted; }
	const char* Help() const override;
	ToolHandle* Handle() override { return m_Options.ShowsGizmo ? &m_Handle : nullptr; }

	bool UseKeys(ModelWork& work) override;
	bool Escape(ModelWork& work) override;

	bool IsReady() const override
	{
		return m_Now.IsPulled() || (m_Now.Body != m_Begun && (m_Thing || !m_Now.Body->Mesh->IsEmpty()));
	}
	bool IsWorthKeeping() const override { return IsReady(); }
	ToolOutcome Finish(ModelWork& work) override;
	bool WantsNext() override { return std::exchange(m_WantsNext, false); }
	void BeginNext(ModelWork& work) override
	{
		Start(work, {}, true);
		SteppedTool::BeginNext(work);
	}
	bool Follow(ModelWork& work) override;

protected:
	bool Work(ModelWork& work) override;
	void Show(ModelWork& work, ToolPreview& preview) override;
	void WhenTaken(ModelWork& work) override
	{
		m_Drag = Drag::None;
		m_IsTaking = false;
		if (m_Options.ShowsGizmo)
		{
			BringNear(work);
			Settle();
		}
	}

private:
	enum class Drag : uint8_t
	{
		None,
		Choose,
		Pull,
		Box,
		Over, // Esc ended it, but the button is still down.
	};
	struct Cells // Of some grid.
	{
		Grid On;
		Patch Which;
	};

	// What it works on, as it was when it was last looked at.
	void Remember(const World& world, EntityId id)
	{
		const Entity entity = world.Find(id);
		m_Thing = id;
		m_Name = world.NameOf(entity);
		m_Content = world.TryGet<EditableMesh>(entity)->Content;
		m_Place = dmat4(WorldMatrix(world, entity));
		const MeshRenderer* look = world.TryGet<MeshRenderer>(entity);
		m_Materials = look ? look->Materials : std::vector<AssetId>();
	}
	void Start(ModelWork& work, EntityId thing, bool gridStays);

	// What the keys and the buttons do.
	void Pull(ModelWork& work, int64_t steps); // Below 0 it is pushed.
	void Slide(int64_t steps);
	void Flip();
	void SetCorners(ModelWork& work, bool isOn); // Off: they are applied.
	static std::optional<CubeState> Resized(const CubeState& state, const Grid& to);
	void Regrid(ModelWork& work, const Grid& to);  // Other cells.
	void Replace(ModelWork& work, const Grid& to); // The grid goes somewhere else.
	void ShowGizmo(ModelWork& work, bool isOn);
	void BringNear(ModelWork& work);
	void UseHandle(ModelWork& work);

	// The body with each corner of the choice taken so many steps out or in. Null: it cannot be worked out, and that
	// was said.
	BodyPtr Pushed(ModelWork& work, const CubeState& state, const std::array<int64_t, 4>& high, double step) const;
	const BodyPtr& Wedged(ModelWork& work, const CubeState& state); // With its corners as they are pulled.
	const BodyPtr& Shown(ModelWork& work) // With other options the corners may be impossible: then without them.
	{
		if (m_Now.IsPulled())
			if (const BodyPtr& wedged = Wedged(work, m_Now))
				return wedged;
		return m_Now.Body;
	}

	// The mouse.
	std::optional<ModelWork::Spot> Under(const ModelWork& work, const CubeBody& body) const;
	std::optional<Patch> UpTo(const ModelWork& work) const; // From the cells that were clicked first to the one there.
	void Aim(const ModelWork& work);
	void Press(ModelWork& work);
	void DragOn(ModelWork& work);
	void LetGo(ModelWork& work);
	void HoldLine(const ModelWork& work);
	std::optional<double> AlongLine(const ModelWork& work) const;
	void PullTo(ModelWork& work, int64_t steps);
	uint8_t CornersAt(const ModelWork& work) const; // Or a side's two.
	EntityId ThingAt(const ModelWork& work) const;

	CubeOptions& m_Options;
	EntityId m_Thing; // The mesh that is changed. None: a new one.
	std::string m_Name;
	Shared<EditMesh> m_Content;
	dmat4 m_Place{1.0};
	std::vector<AssetId> m_Materials;
	BodyPtr m_Begun;
	bool m_WantsNext = false;

	std::optional<Cells> m_Hover; // What a click would choose; with Shift, all of it.
	uint8_t m_HotCorners = 0;
	bool m_IsTaking = false; // The grid from the next mesh that is clicked.
	EntityId m_HotThing;

	Drag m_Drag = Drag::None;
	CubeState m_Held; // As all was before it.
	ImVec2 m_PressedAt{};
	bool m_IsMoving = false, m_IsByKey = false; // By Ctrl.
	struct
	{
		dvec3 At{0.0}, Way{0.0};
		double Begun = 0, PerPoint = 0;
		bool IsSteep = false;
		dvec2 Along{0, -1};
	} m_Line; // That the pointer pulls along.
	int64_t m_Pulled = 0;
	std::map<int64_t, BodyPtr> m_Tried;

	ToolHandle m_Handle, m_ShownHandle;
	Grid m_HandledGrid;
	bool m_IsHandled = false;
	dvec3 m_Degrees{0.0}; // As they were typed, and the turn they made.
	std::array<double, 4> m_DegreesOf{0, 0, 0, 2};

	// A key that is held goes on only while it is heard in every picture.
	ImGuiKeyChord m_Key = 0;
	int m_KeyFrame = -1;

	struct
	{
		CubeState Of;
		bool IsCrosswise = false, KeepsSides = false;
		BodyPtr Body;
	} m_Wedge;
	BodyPtr m_EdgesOf;
	std::vector<std::array<dvec3, 2>> m_Edges;
};

// --- beginning and ending ---

void CubeGridTool::Start(ModelWork& work, EntityId thing, bool gridStays)
{
	const Grid before = m_Now.Lattice;
	m_Now = {};
	m_Now.Look = ShapeLook::Of(work.Made);
	m_Drag = Drag::None;
	m_IsTaking = false;
	m_Thing = {};
	const Grid sizes{
		.Base = m_Options.Sizes.Base, .Power = m_Options.Sizes.Power, .IsDoubling = m_Options.Sizes.IsDoubling};
	m_Now.Lattice = gridStays ? before : sizes;
	m_Now.IsPlaced = gridStays || thing;
	CubeBody body;
	if (thing)
	{
		Remember(work.Shared.Edited.Scene(), thing);
		EditMesh mesh = *m_Content;
		const size_t first = mesh.Triangles[0].Material; // It goes on with the same.
		Move(mesh, m_Place);
		body = {std::move(mesh), m_Materials};
		work.Made.Material = first < m_Materials.size() ? m_Materials[first] : AssetId();
		m_Now.Look.Material = work.Made.Material;
		m_Now.Lattice = GridOf(*m_Content, m_Place, sizes);
	}
	m_Now.Body = m_Begun = std::make_shared<const CubeBody>(std::move(body));
}

// It was moved, or painted: what was built goes along.
bool CubeGridTool::Follow(ModelWork& work)
{
	const World& world = work.Shared.Edited.Scene();
	const Entity entity = world.Find(m_Thing);
	const EditableMesh* mesh = entity == Entity::None ? nullptr : world.TryGet<EditableMesh>(entity);
	if (!mesh || !(mesh->Content == m_Content))
		return false;
	const dmat4 from = m_Place;
	const std::vector<AssetId> materials = m_Materials;
	Remember(world, m_Thing);
	if (std::abs(glm::determinant(dmat3(from))) < 1e-12)
		return false;
	const bool isElsewhere = from != m_Place;
	const dmat4 along = m_Place * glm::inverse(from);
	std::map<BodyPtr, BodyPtr> others;
	const auto taken = [&](const BodyPtr& body)
	{
		if (!body)
			return body;
		BodyPtr& other = others[body];
		if (!other)
		{
			CubeBody changed = *body;
			if (isElsewhere)
			{
				EditMesh moved = *body->Mesh;
				Move(moved, along);
				changed.Mesh = std::move(moved);
			}
			for (size_t i = 0; i < std::min({changed.Materials.size(), materials.size(), m_Materials.size()}); i++)
				if (materials[i] != m_Materials[i])
					changed.Materials[i] = m_Materials[i];
			other = std::make_shared<const CubeBody>(std::move(changed));
		}
		return other;
	};
	const auto take = [&](CubeState& state)
	{
		state.Body = taken(state.Body);
		if (!isElsewhere)
			return;
		const auto axis = [&](int i) { return dvec3(along * dvec4(state.Lattice.Axis(i), 0)); };
		const dvec3 x = axis(0), y = axis(1), z = axis(2);
		state.Lattice.At = dvec3(along * dvec4(state.Lattice.At, 1));
		state.Lattice.Turn = TurnOf(x, y);
		// Larger, or mirrored: the cells are not.
		if (glm::length(Direction(x) - x) + glm::length(Direction(y) - y) + glm::length(z - state.Lattice.Axis(2)) >
			1e-5)
		{
			state.Choice.reset();
			state.HasCorners = false;
			state.High = {};
		}
	};
	m_Begun = taken(m_Begun);
	EachState(take);
	take(m_Held);
	return true;
}

ToolOutcome CubeGridTool::Finish(ModelWork& work)
{
	if (m_Drag == Drag::Pull)
		m_Now = m_Held;
	m_Drag = Drag::None;
	SetCorners(work, false);
	ToolOutcome outcome;
	if (m_Now.Body == m_Begun)
		return outcome;
	EditMesh mesh = *m_Now.Body->Mesh;
	if (mesh.IsEmpty())
	{
		outcome.Label = "Delete " + m_Name;
		if (m_Thing)
			outcome.Gone = {m_Thing};
		return outcome;
	}
	ToolOutcome::Thing thing{.Entity = m_Thing, .Name = "CubeGrid", .Materials = m_Now.Body->Materials};
	outcome.Label = m_Thing ? "CubeGrid on " + m_Name : "Make CubeGrid";
	dmat4 place = m_Place;
	if (!m_Thing) // On the middle of its bottom, turned as the grid is.
	{
		Extent box; // In cells.
		for (const dvec3& point : mesh.Points)
			box.Add(m_Now.Footing.ToCells(point));
		Grid foot = m_Now.Footing;
		foot.At = Clean(foot.ToWorld({box.Middle().x, box.Min.y, box.Middle().z}));
		thing.Place = PlaceOf(foot);
		place = dmat4(ToMatrix(thing.Place));
	}
	Move(mesh, glm::inverse(place));
	thing.Mesh = std::move(mesh);
	outcome.Things.push_back(std::move(thing));
	return outcome;
}

// --- what the keys and the buttons do ---

BodyPtr CubeGridTool::Pushed(
	ModelWork& work, const CubeState& state, const std::array<int64_t, 4>& high, double step) const
{
	CubeBody body = *state.Body;
	if (body.Mesh->IsEmpty())
		body.Materials.clear();
	// Those of the mesh can be fewer than its triangles name; then the rest has none.
	for (const EditTriangle& triangle : body.Mesh->Triangles)
		if (triangle.Material >= body.Materials.size())
			body.Materials.resize(triangle.Material + size_t(1));
	auto material = std::ranges::find(body.Materials, state.Look.Material);
	if (material == body.Materials.end())
		material = body.Materials.insert(material, state.Look.Material);
	EditMesh mesh = *body.Mesh;
	const Result<bool> isChanged = Push(mesh, state.ChoiceGrid(), state.Choice->Cells,
		{.Steps = high[0],
			.ByCorners = high != Alike(high[0]),
			.Corners = high,
			.Crosswise = m_Options.IsCrosswise,
			.KeepSides = m_Options.KeepsSides,
			.UvMetres = state.Look.UvMetres,
			.Material = static_cast<uint16_t>(material - body.Materials.begin()),
			.Step = step});
	if (!isChanged)
	{
		work.Shared.Say("CubeGrid: " + isChanged.GetError().Message, LogLevel::Warning);
		return nullptr;
	}
	if (!*isChanged)
		return state.Body;
	body.Mesh = std::move(mesh);
	return std::make_shared<const CubeBody>(std::move(body));
}

const BodyPtr& CubeGridTool::Wedged(ModelWork& work, const CubeState& state)
{
	if (m_Wedge.Of == state && m_Wedge.IsCrosswise == m_Options.IsCrosswise &&
		m_Wedge.KeepsSides == m_Options.KeepsSides)
		return m_Wedge.Body;
	CubeState from = state;
	const int64_t low = std::ranges::min(state.High);
	if (low < 0 && std::ranges::max(state.High) > 0)
	{
		// Some out and some in: all of it goes down to the lowest, and the others up from there.
		from.Body = Pushed(work, state, Alike(low), state.Step);
		from.Choice = Slid(*state.Choice, state.Lattice, double(low) * state.Step);
		for (int64_t& high : from.High)
			high -= low;
	}
	BodyPtr body = from.Body ? Pushed(work, from, from.High, state.Step) : nullptr;
	m_Wedge = {state, m_Options.IsCrosswise, m_Options.KeepsSides, std::move(body)};
	return m_Wedge.Body;
}

// Where it cannot be worked out, all stays as it was.
void CubeGridTool::Pull(ModelWork& work, int64_t steps)
{
	if (!m_Now.Choice)
		return work.Shared.Say("Choose cells first: click one, or drag over several");
	if (m_Now.HasCorners && !m_Now.Marked)
		return work.Shared.Say("Choose corners first: click them, or drag a box round them");
	CubeState next = m_Now;
	const double cell = m_Now.Lattice.Cell();
	if (m_Now.HasCorners)
	{
		for (size_t i = 0; i < 4; i++)
			if (m_Now.Marked >> i & 1)
				next.High[i] += steps * std::llround(cell / m_Now.Step);
		if (next.IsPulled() && !Wedged(work, next))
			return;
	}
	else
	{
		BodyPtr body = Pushed(work, m_Now, Alike(steps), cell);
		if (!body)
			return;
		if (steps < 0 && body == m_Now.Body)
			work.Shared.Say("Nothing of the mesh is there: only what was built can be pushed in");
		next.Build(std::move(body));
		next.Choice = Slid(*m_Now.Choice, m_Now.Lattice, double(steps) * cell);
		next.IsPlaced = true;
	}
	m_Now = std::move(next);
}

void CubeGridTool::Slide(int64_t steps)
{
	if (m_Now.Choice && !m_Now.HasCorners)
		m_Now.Choice = Slid(*m_Now.Choice, m_Now.Lattice, double(steps) * m_Now.Lattice.Cell());
}

void CubeGridTool::Flip()
{
	if (!m_Now.Choice || m_Now.HasCorners)
		return;
	m_Now.Choice->Cells = Flipped(m_Now.Choice->Cells);
	m_Now.Choice->First = Flipped(m_Now.Choice->First);
}

void CubeGridTool::SetCorners(ModelWork& work, bool isOn)
{
	if (isOn == m_Now.HasCorners)
		return;
	if (isOn && !m_Now.Choice)
		return work.Shared.Say("Choose cells first: their corners are what is pulled");
	CubeState next = m_Now;
	next.HasCorners = isOn;
	next.Marked = 0;
	next.High = {};
	next.Step = m_Now.Lattice.Cell();
	if (m_Now.IsPulled())
	{
		next.Build(Shown(work));
		next.IsPlaced = true;
		if (m_Now.High == Alike(m_Now.High[0]))
			next.Choice = Slid(*m_Now.Choice, m_Now.Lattice, double(m_Now.High[0]) * m_Now.Step);
	}
	m_Now = std::move(next);
}

// With other cells what is chosen stays where it is. None: the corners were pulled by steps that these are not made of.
std::optional<CubeState> CubeGridTool::Resized(const CubeState& state, const Grid& to)
{
	CubeState next = state;
	next.Lattice = to;
	next.Step = to.Cell();
	if (state.Choice)
		if (const auto choice = ChoiceOn(to, state.Choice->Cells, state.Choice->First, state.ChoiceGrid()))
			next.Choice = choice;
	if (!state.IsPulled())
		return next;
	const auto isWhole = [](double x) { return std::abs(x - std::round(x)) < 1e-6; };
	for (Grid grid = to; grid.Power >= 0; grid.Power--)
	{
		const double times = state.Step / grid.Cell();
		if (!isWhole(to.Cell() / grid.Cell()) ||
			!std::ranges::all_of(state.High, [&](int64_t high) { return isWhole(double(high) * times); }))
			continue;
		for (int64_t& high : next.High)
			high = std::llround(double(high) * times);
		next.Step = grid.Cell();
		return next;
	}
	return {};
}

void CubeGridTool::Regrid(ModelWork& work, const Grid& to)
{
	if (to == m_Now.Lattice)
		return;
	if (std::optional<CubeState> next = Resized(m_Now, to))
		m_Now = std::move(*next);
	else
		work.Shared.Say("The corners were pulled by other steps: press Z first");
}

void CubeGridTool::Replace(ModelWork& work, const Grid& to)
{
	if (to == m_Now.Lattice)
		return;
	SetCorners(work, false);
	std::optional<CellChoice> choice;
	if (m_Now.Choice)
		choice = ChoiceOn(to, m_Now.Choice->Cells, m_Now.Choice->First, m_Now.ChoiceGrid());
	m_Now.Lattice = to;
	m_Now.Choice = choice;
	m_Now.IsPlaced = true;
}

void CubeGridTool::ShowGizmo(ModelWork& work, bool isOn)
{
	m_Options.ShowsGizmo = isOn;
	if (!isOn)
		return;
	Record();
	BringNear(work);
	Settle();
}

// The grid's origin may be far away: it comes by whole cells, which changes nothing but where the gizmo stands.
void CubeGridTool::BringNear(ModelWork& work)
{
	const Grid before = m_Now.Lattice;
	const auto isSeen = [&](const dvec3& place)
	{
		const std::optional<ImVec2> at = work.OnScreen(place);
		const float edge = Pixels(60);
		return at && at->x > work.Low.x + edge && at->x < work.High.x - edge && at->y > work.Low.y + edge &&
			   at->y < work.High.y - edge && work.MetresPerPoint(place) * 40 < std::max(1.0, before.Cell());
	};
	if (isSeen(before.At) || (!m_Now.Choice && !m_Hover))
		return;
	dvec3 to{0.0};
	if (m_Now.Choice)
	{
		const std::array<dvec3, 4> corners = CornersOf(m_Now.ChoiceGrid(), m_Now.Choice->Cells);
		const dvec3 eye = work.SightAt({(work.Low.x + work.High.x) / 2, (work.Low.y + work.High.y) / 2}).From;
		to = before.ToCells(
			*std::ranges::min_element(corners, {}, [&](const dvec3& corner) { return glm::length(corner - eye); }));
	}
	else
		to = before.ToCells(CornersOf(m_Hover->On, m_Hover->Which)[0]);
	to = glm::round(to);
	// The ground plane stays the same if that can be seen.
	if (const dvec3 low(to.x, 0, to.z); isSeen(before.ToWorld(low)))
		to = low;
	m_Now.Lattice.At = before.ToWorld(to);
	if (!m_Now.Choice)
		return;
	CellChoice& choice = *m_Now.Choice;
	choice.Own.At -= to * before.Cell();
	choice = ChoiceOn(m_Now.Lattice, choice.Cells, choice.First, m_Now.ChoiceGrid()).value_or(choice);
}

bool CubeGridTool::UseKeys(ModelWork& work)
{
	const ImGuiKeyChord mods = ImGui::GetIO().KeyMods;
	const int frame = ImGui::GetFrameCount();
	if (std::exchange(m_KeyFrame, frame) != frame - 1 ||
		(m_Key && !ImGui::IsKeyDown(static_cast<ImGuiKey>(m_Key & ~ImGuiMod_Mask_))))
		m_Key = 0;
	const auto isPressed = [&](ImGuiKey key, bool repeats)
	{
		if (ImGui::IsKeyPressed(key, false))
		{
			m_Key = key | mods;
			return true;
		}
		return repeats && m_Key == (key | mods) && ImGui::IsKeyPressed(key, true);
	};
	for (const int way : {1, -1})
	{
		if (!isPressed(way > 0 ? ImGuiKey_E : ImGuiKey_Q, true))
			continue;
		if (mods == ImGuiMod_None)
			Pull(work, way * m_Options.Blocks);
		else if (mods == ImGuiMod_Shift)
			Slide(way);
		else if (mods == ImGuiMod_Ctrl)
			Regrid(work, Sized(m_Now.Lattice, way));
		else
			return false;
		return true;
	}
	if (mods != ImGuiMod_None)
		return false;
	if (isPressed(ImGuiKey_Z, false))
		SetCorners(work, !m_Now.HasCorners);
	else if (isPressed(ImGuiKey_T, false))
		Flip();
	else if (isPressed(ImGuiKey_R, false))
		ShowGizmo(work, !m_Options.ShowsGizmo);
	else
		return false;
	return true;
}

bool CubeGridTool::Escape(ModelWork&)
{
	if (m_Drag != Drag::None)
	{
		m_Now = m_Held;
		m_Drag = Drag::Over;
		return true;
	}
	if (std::exchange(m_IsTaking, false))
		return true;
	if (!m_Now.Choice)
		return false;
	if (!m_Now.HasCorners)
		m_Now.Choice.reset();
	m_Now.HasCorners = false; // As it was before.
	m_Now.Marked = 0;
	m_Now.High = {};
	return true;
}

// --- the mouse ---

std::optional<ModelWork::Spot> CubeGridTool::Under(const ModelWork& work, const CubeBody& body) const
{
	std::optional<ModelWork::Spot> best;
	double nearest = 1e300;
	if (const std::optional<MeshHit> hit = FindHit(*body.Mesh, work.From, work.Way))
	{
		best = {hit->At, hit->Normal};
		nearest = hit->Distance;
	}
	if (m_Options.HitsOthers)
		if (const std::optional<ModelWork::Spot> spot = work.SurfaceOn(work.From, work.Way))
			if (const double away = glm::dot(spot->At - work.From, work.Way); away < nearest - 2e-3)
			{
				best = spot;
				nearest = away;
			}
	const auto onPlane = [&](const dvec3& through, const dvec3& normal)
	{
		const double facing = glm::dot(normal, work.Way), away = glm::dot(normal, through - work.From) / facing;
		if (away > 0 && away < nearest)
			best = {work.From + work.Way * away, facing < 0 ? normal : -normal};
	};
	const Grid& grid = m_Now.Lattice;
	const dvec3 up = grid.Axis(1);
	const double down = std::abs(glm::dot(up, work.Way));
	if ((!best || m_Options.HitsPlaneIfCloser) && down > 1e-6)
		onPlane(grid.At, up);
	if (!best && work.IsParallel() && down < 1e-3)
	{
		// From the side that ground is a line: then the plane of the grid that one looks at.
		const dvec3 x = grid.Axis(0), z = grid.Axis(2);
		onPlane(m_Now.IsPlaced ? grid.At : work.Center(),
			std::abs(glm::dot(x, work.Way)) > std::abs(glm::dot(z, work.Way)) ? x : z);
	}
	if (best && grid.Cell() < 1.5 * work.MetresPerPoint(best->At)) // Too far away to say which cell.
		best.reset();
	return best;
}

std::optional<Patch> CubeGridTool::UpTo(const ModelWork& work) const
{
	const Patch& first = m_Now.Choice->First;
	const Grid on = m_Now.ChoiceGrid(), grid = Levelled(m_Now.Lattice, first, on);
	const Patch begun = OnGrid(first, on, grid);
	std::optional<Patch> cell = CellOn(grid, begun, work.From, work.Way);
	if (!cell)
		return {};
	for (size_t k = 0; k < 2; k++)
	{
		cell->Lo[k] = std::clamp(cell->Lo[k], begun.Lo[k] - s_Farthest, begun.Hi[k] + s_Farthest - 1);
		cell->Hi[k] = cell->Lo[k] + 1;
	}
	return Spanned(first, OnGrid(*cell, grid, on));
}

void CubeGridTool::Aim(const ModelWork& work)
{
	m_Hover.reset();
	m_HotCorners = 0;
	m_HotThing = {};
	if (!work.IsOver || !work.IsFree || m_Drag != Drag::None)
		return;
	if (m_IsTaking)
		m_HotThing = ThingAt(work);
	else if (m_Now.HasCorners)
		m_HotCorners = CornersAt(work);
	else if (work.HasCtrl() && m_Now.Choice)
		return; // A press pulls what is chosen.
	else if (work.HasShift() && m_Now.Choice)
	{
		if (const std::optional<Patch> cells = UpTo(work))
			m_Hover = {m_Now.ChoiceGrid(), *cells};
	}
	else if (const std::optional<ModelWork::Spot> under = Under(work, *m_Now.Body))
	{
		const Grid on = m_Now.IsPlaced ? m_Now.Lattice : Fitted(m_Now.Lattice, under->At, under->Normal);
		m_Hover = {on, CellAt(on, under->At, under->Normal, work.Way, m_Options.Side, m_Options.Tolerance)};
	}
}

// The line the pointer pulls along: through what was taken hold of, square to the chosen cells.
void CubeGridTool::HoldLine(const ModelWork& work)
{
	const Grid on = m_Now.ChoiceGrid();
	const Patch& cells = m_Now.Choice->Cells;
	const dvec3 way = NormalOf(on, cells);
	m_Line = {.Way = way};
	int count = 0;
	for (size_t i = 0; i < 4; i++)
		if (!m_Now.HasCorners || m_Now.Marked >> i & 1)
		{
			m_Line.At += m_Now.Corner(i);
			count++;
		}
	m_Line.At /= std::max(count, 1);
	if (!m_Now.HasCorners)
		if (const std::optional<Patch> cell = CellOn(on, cells, work.From, work.Way);
			cell && cell->Lo[0] >= cells.Lo[0] && cell->Lo[1] >= cells.Lo[1] && cell->Hi[0] <= cells.Hi[0] &&
			cell->Hi[1] <= cells.Hi[1])
			m_Line.At = work.From + work.Way * (glm::dot(way, m_Line.At - work.From) / glm::dot(way, work.Way));
	// Seen from its end a line has no length on the screen: then so many points up are so many metres out.
	m_Line.PerPoint = work.MetresPerPoint(m_Line.At);
	m_Line.IsSteep = std::abs(glm::dot(work.WayTo(m_Line.At), way)) > 0.95;
	const std::optional<ImVec2> from = work.OnScreen(m_Line.At),
								to = work.OnScreen(m_Line.At + way * (m_Line.PerPoint * 40));
	if (from && to)
		if (const dvec2 along(to->x - from->x, to->y - from->y); glm::length(along) > Pixels(4))
			m_Line.Along = glm::normalize(along);
	m_Line.Begun = AlongLine(work).value_or(0);
}

std::optional<double> CubeGridTool::AlongLine(const ModelWork& work) const
{
	if (m_Line.IsSteep)
	{
		const ImVec2 at = ImGui::GetIO().MousePos;
		return glm::dot(dvec2(at.x - m_PressedAt.x, at.y - m_PressedAt.y), m_Line.Along) / Pixels(1) * m_Line.PerPoint *
			   1.5;
	}
	// Where the line comes nearest to that of the sight.
	const dvec3 to = m_Line.At - work.From;
	const double across = glm::dot(m_Line.Way, work.Way),
				 along =
					 (across * glm::dot(work.Way, to) - glm::dot(m_Line.Way, to)) / std::max(1 - across * across, 1e-9);
	if (glm::dot(work.Way, to) + along * across < 0.01) // Behind the eye.
		return {};
	return along - m_Line.Begun;
}

void CubeGridTool::PullTo(ModelWork& work, int64_t steps)
{
	steps = std::clamp(steps, -s_Farthest, s_Farthest);
	if (steps == m_Pulled)
		return;
	const double cell = m_Held.Lattice.Cell();
	CubeState next = m_Held;
	if (m_Held.HasCorners)
		for (size_t i = 0; i < 4; i++)
			if (m_Held.Marked >> i & 1)
				next.High[i] += steps * std::llround(cell / m_Held.Step);
	const auto [tried, isNew] = m_Tried.try_emplace(steps);
	if (isNew)
		tried->second = steps == 0 || (m_Held.HasCorners && !next.IsPulled()) ? m_Held.Body
						: m_Held.HasCorners                                   ? Wedged(work, next)
											: Pushed(work, m_Held, Alike(steps), cell);
	if (!tried->second) // It stays as far as it came.
		return;
	if (!m_Held.HasCorners && steps != 0)
	{
		next.Build(tried->second);
		next.Choice = Slid(*m_Held.Choice, m_Held.Lattice, double(steps) * cell);
		next.IsPlaced = true;
	}
	m_Now = std::move(next);
	m_Pulled = steps;
}

uint8_t CubeGridTool::CornersAt(const ModelWork& work) const
{
	const ImVec2 at = ImGui::GetIO().MousePos;
	const dvec2 pointer(at.x, at.y);
	std::array<std::optional<dvec2>, 4> corners;
	int best = -1;
	double nearest = Pixels(12);
	for (size_t i = 0; i < 4; i++)
	{
		if (const std::optional<ImVec2> seen = work.OnScreen(m_Now.Corner(i)))
			corners[i] = dvec2(seen->x, seen->y);
		if (const double away = corners[i] ? glm::length(pointer - *corners[i]) : 1e9; away < nearest)
		{
			nearest = away;
			best = static_cast<int>(i);
		}
	}
	if (best >= 0)
		return static_cast<uint8_t>(1 << best);
	nearest = Pixels(7);
	for (int i = 0; i < 4; i++)
	{
		const std::optional<dvec2>&a = corners[size_t(i)], &b = corners[size_t(i + 1) % 4];
		if (!a || !b)
			continue;
		const dvec2 along = *b - *a;
		const double share =
			std::clamp(glm::dot(pointer - *a, along) / std::max(1.0, glm::dot(along, along)), 0.0, 1.0);
		if (const double away = glm::length(*a + along * share - pointer); away < nearest)
		{
			nearest = away;
			best = i;
		}
	}
	return best < 0 ? uint8_t(0) : static_cast<uint8_t>(1 << best | 1 << (best + 1) % 4);
}

EntityId CubeGridTool::ThingAt(const ModelWork& work) const
{
	EntityId best;
	double nearest = 1e300;
	const std::optional<ModelWork::Spot> first = work.SurfaceOn(work.From, work.Way);
	if (first) // What stands before it is in the way.
		nearest = glm::dot(first->At - work.From, work.Way) + 0.02;
	const World& world = work.Shared.Edited.Scene();
	for (const World::OutlineEntry& entry : world.Outline())
	{
		const EditableMesh* mesh = world.TryGet<EditableMesh>(entry.At);
		if (!mesh || mesh->Content->IsEmpty() || work.Shared.Edited.IsHidden(entry.At))
			continue;
		const dmat4 back = glm::inverse(dmat4(WorldMatrix(world, entry.At)));
		const std::optional<MeshHit> hit =
			FindHit(*mesh->Content, dvec3(back * dvec4(work.From, 1)), dvec3(back * dvec4(work.Way, 0)), false);
		if (!hit || hit->Distance >= nearest)
			continue;
		nearest = hit->Distance;
		best = world.IdOf(entry.At);
	}
	return best;
}

void CubeGridTool::Press(ModelWork& work)
{
	if (m_IsTaking)
	{
		if (!m_HotThing)
			return work.Shared.Say("Click one of the meshes that were made here; Esc leaves the grid as it is");
		const World& world = work.Shared.Edited.Scene();
		const Entity entity = world.Find(m_HotThing);
		m_IsTaking = false;
		return Replace(work,
			GridOf(*world.TryGet<EditableMesh>(entity)->Content, dmat4(WorldMatrix(world, entity)), m_Now.Lattice));
	}
	const auto keep = [&] // Choosing is a step of its own, before the pull.
	{
		Record();
		m_Held = m_Now;
	};
	keep();
	m_PressedAt = ImGui::GetIO().MousePos;
	m_IsMoving = false;
	m_Pulled = 0;
	m_IsByKey = work.HasCtrl();
	m_Tried.clear();
	if (m_Now.HasCorners)
	{
		if (m_HotCorners && !m_IsByKey)
		{
			if (work.HasShift())
				m_Now.Marked ^= m_HotCorners;
			else if ((m_Now.Marked & m_HotCorners) != m_HotCorners)
				m_Now.Marked = m_HotCorners;
		}
		const bool pulls = m_IsByKey ? m_Now.Marked || m_HotCorners : m_HotCorners && m_Now.Marked;
		if (pulls && m_IsByKey && !m_Now.Marked)
		{
			m_Now.Marked = m_HotCorners;
			m_IsByKey = false;
		}
		keep();
		m_Drag = pulls ? Drag::Pull : Drag::Box;
	}
	else if (m_IsByKey && m_Now.Choice)
		m_Drag = Drag::Pull;
	else if (work.HasShift() && m_Now.Choice && m_Hover)
	{
		m_Now.Choice->Cells = m_Hover->Which;
		m_Drag = Drag::Choose;
	}
	else if (m_Hover)
	{
		m_Now.Lattice = m_Hover->On;
		m_Now.Choice = ChoiceOn(m_Hover->On, m_Hover->Which, m_Hover->Which, m_Hover->On);
		m_Drag = Drag::Choose;
		if (m_IsByKey)
		{
			keep();
			m_Drag = Drag::Pull;
		}
	}
	else
	{
		m_Now.Choice.reset();
		m_Drag = Drag::Over;
	}
	if (m_Drag == Drag::Pull)
		HoldLine(work);
	m_Hover.reset();
}

void CubeGridTool::DragOn(ModelWork& work)
{
	const ImVec2 at = ImGui::GetIO().MousePos;
	m_IsMoving |= ImGui::IsMousePosValid(&at) && std::hypot(at.x - m_PressedAt.x, at.y - m_PressedAt.y) > Pixels(4);
	if (!m_IsMoving)
		return;
	if (m_Drag == Drag::Choose)
	{
		if (const std::optional<Patch> cells = UpTo(work))
			m_Now.Choice->Cells = *cells;
	}
	else if (m_Drag == Drag::Pull)
		if (const std::optional<double> metres = AlongLine(work))
			PullTo(work, std::llround(std::clamp(*metres / m_Now.Lattice.Cell(), -1e9, 1e9)));
}

void CubeGridTool::LetGo(ModelWork& work)
{
	const ImVec2 at = ImGui::GetIO().MousePos;
	if (m_Drag == Drag::Pull && m_Now.HasCorners && m_IsByKey && !m_IsMoving)
		m_Now.Marked ^= CornersAt(work);
	else if (m_Drag == Drag::Box)
	{
		const ImRect box(ImMin(at, m_PressedAt), ImMax(at, m_PressedAt));
		if (!work.HasShift() && !work.HasCtrl())
			m_Now.Marked = 0;
		for (size_t i = 0; i < 4 && m_IsMoving; i++)
			if (const std::optional<ImVec2> corner = work.OnScreen(m_Now.Corner(i)); corner && box.Contains(*corner))
				m_Now.Marked |= static_cast<uint8_t>(1 << i);
	}
	else if (m_Drag == Drag::Choose && m_Options.ShowsGizmo)
		BringNear(work);
	m_Drag = Drag::None;
	m_Tried.clear();
}

void CubeGridTool::UseHandle(ModelWork& work)
{
	if (m_Handle.IsHeld && !std::exchange(m_IsHandled, true))
	{
		SetCorners(work, false);
		Record();
	}
	if (!(m_Handle == m_ShownHandle)) // The gizmo moved it.
	{
		const Placement &to = m_Handle.Place, &from = m_ShownHandle.Place;
		Grid grid = m_HandledGrid;
		// To a tenth of a millimetre: a float says no more about it.
		grid.At += glm::round(dvec3(to.Position - from.Position) * 1e4) / 1e4;
		if (to.Rotation != from.Rotation)
			grid.Turn = TurnOf(dvec3(to.Rotation * vec3(1, 0, 0)), dvec3(to.Rotation * vec3(0, 1, 0)));
		if (grid != m_Now.Lattice)
		{
			m_Now.Lattice = grid;
			m_Now.IsPlaced = true;
		}
	}
	if (m_Handle.IsHeld)
		return;
	m_IsHandled = false;
	m_HandledGrid = m_Now.Lattice;
	m_Handle.Place = PlaceOf(m_HandledGrid);
	m_ShownHandle = m_Handle;
}

bool CubeGridTool::Work(ModelWork& work)
{
	m_Options.Sizes = m_Now.Lattice;
	UseHandle(work);
	const ImGuiIO& io = ImGui::GetIO();
	// The grid to where the middle button is clicked.
	if (work.IsOver && work.IsFree && m_Drag == Drag::None && io.KeyMods == ImGuiMod_Ctrl &&
		ImGui::IsMouseClicked(ImGuiMouseButton_Middle))
		if (const std::optional<ModelWork::Spot> under = Under(work, *Shown(work)))
			Replace(work, Seated(m_Now.Lattice, under->At, under->Normal));
	Aim(work);
	if (m_Drag != Drag::None)
	{
		DragOn(work);
		if (!work.IsHeld)
			LetGo(work);
	}
	else if (work.IsPressed)
		Press(work);
	return m_Drag == Drag::None && !m_Handle.IsHeld;
}

// --- what is seen ---

void CubeGridTool::Show(ModelWork& work, ToolPreview& preview)
{
	const BodyPtr& body = Shown(work);
	preview.Hidden = m_Thing;
	if (!body->Mesh->IsEmpty())
		preview.Bodies.push_back({{body->Mesh}, {.Materials = body->Materials}});
	if (m_EdgesOf != body)
	{
		m_EdgesOf = body;
		m_Edges.clear();
		for (const auto& [a, b] : Borders(*body->Mesh))
			m_Edges.push_back({body->Mesh->Points[a], body->Mesh->Points[b]});
	}
	Sketch sketch(work, preview);
	for (const auto& [from, to] : m_Edges)
		sketch.Line(from, to, IM_COL32(12, 14, 17, 190), 1.3f, 0.06f);

	Grid grid = m_Now.Lattice; // It lies on the plane of what is chosen, or pointed at.
	std::optional<Patch> on;
	if (m_Now.Choice)
	{
		grid = Levelled(grid, m_Now.Choice->Cells, m_Now.ChoiceGrid());
		on = OnGrid(m_Now.Choice->Cells, m_Now.ChoiceGrid(), grid);
	}
	else if (m_Hover)
	{
		grid = m_Hover->On;
		on = m_Hover->Which;
	}
	if (on)
	{
		// As fine as it can be told where it comes nearest to the eye.
		dvec3 cells = grid.ToCells(work.From);
		cells[on->Axis] = double(on->Plane);
		for (int k = 0; k < 2; k++)
		{
			double& along = cells[(on->Axis + 1 + k) % 3];
			along = std::clamp(along, double(on->Lo[size_t(k)]), double(on->Hi[size_t(k)]));
		}
		const double metres = work.MetresPerPoint(grid.ToWorld(cells));
		const Fineness fine = Fineness::Of(grid, grid.Cell() / metres);
		if (m_Now.Choice)
		{
			const Grid own = m_Now.ChoiceGrid();
			const Patch& chosen = m_Now.Choice->Cells;
			if (m_Options.ShowsGrid)
				SketchGrid(sketch, grid, *on, fine, Kept(chosen, own, grid).has_value());
			if (m_Now.HasCorners)
				SketchCorners(sketch, m_Now, m_Options.IsCrosswise);
			else // Its cells to one of the grid's.
				SketchChosen(sketch, own, chosen,
					fine.Step * std::max<int64_t>(1, std::llround(grid.Cell() / own.Cell())),
					std::clamp(grid.Cell() * 0.5, 16 * metres, 56 * metres));
		}
		else if (m_Options.ShowsGrid)
			SketchGrid(sketch, grid, *on, fine, true);
	}
	if (m_Hover)
	{
		const std::array<dvec3, 4> corners = CornersOf(m_Hover->On, m_Hover->Which);
		sketch.Face(corners, White(0.09f), 0.2f);
		sketch.Line(corners, true, White(0.85f), 1.5f, 0.35f);
	}
	if (m_HotThing)
	{
		const World& world = work.Shared.Edited.Scene();
		const Entity entity = world.Find(m_HotThing);
		const EditMesh& mesh = *world.TryGet<EditableMesh>(entity)->Content;
		const dmat4 place(WorldMatrix(world, entity));
		const auto at = [&](uint32_t point) { return dvec3(place * dvec4(mesh.Points[point], 1)); };
		for (const auto& [a, b] : Borders(mesh))
			sketch.Line(at(a), at(b), s_DrawnInk, 2, 0.3f);
	}
}

void CubeGridTool::DrawOver(ModelWork& work, ImDrawList* list)
{
	const ImVec2 pointer = ImGui::GetIO().MousePos;
	const double cell = m_Now.Lattice.Cell();
	if (m_Now.HasCorners && m_Now.Choice)
	{
		if (m_Drag == Drag::Box && m_IsMoving)
		{
			const ImVec2 low = ImMin(pointer, m_PressedAt), high = ImMax(pointer, m_PressedAt);
			list->AddRectFilled(low, high, Fade(s_Colors.Accent, 0.16f));
			list->AddRect(low, high, s_Colors.AccentHot, 0, Pixels(1));
		}
		for (size_t i = 0; i < 4; i++)
		{
			const std::optional<ImVec2> at = work.OnScreen(m_Now.Corner(i));
			if (!at)
				continue;
			const bool isMarked = m_Now.Marked >> i & 1;
			DrawPoint(list, *at, m_HotCorners >> i & 1, std::format("Corner {}", i + 1));
			if (isMarked)
				list->AddCircleFilled(*at, Pixels(4.5f), s_Colors.AccentHot);
			if (!m_Now.High[i])
				continue;
			const std::string text = std::format("{:+}", Hundredths(m_Now.Tops()[i] / cell));
			PushFace(Face::Strong, 12);
			const ImVec2 low(std::floor(at->x + Pixels(11)), std::floor(at->y - Pixels(24))),
				high(low.x + TextWidth(text) + Pixels(10), low.y + Pixels(19));
			list->AddRectFilled(low, high, s_Colors.Glass, Pixels(4));
			TextIn(list, low, high, text, isMarked ? s_Colors.Bright : s_Colors.Dim, 0.5f);
			PopFace();
		}
	}
	const std::string size = LengthText(cell);
	if (m_Drag == Drag::Pull)
		DrawReading(work, list, std::format("{:+} | {}", m_Pulled, LengthText(double(m_Pulled) * cell)));
	else if (m_Hover && (!m_Now.Choice || work.HasShift())) // What a click would choose.
		DrawReading(work, list, std::format("{} | {}", SizeText(m_Hover->Which, m_Hover->On.Cell() / cell), size));
	else if (m_Now.Choice)
	{
		// At its lowest corner on the screen. Where the gizmo stands there, over its highest.
		std::optional<ImVec2> end;
		for (size_t i = 0; i < 4; i++)
			if (const std::optional<ImVec2> at = work.OnScreen(m_Now.Corner(i));
				at && (!end || (m_Options.ShowsGizmo ? at->y < end->y : at->y > end->y)))
				end = at;
		if (end && end->x > work.Low.x && end->x < work.High.x && end->y > work.Low.y && end->y < work.High.y)
			DrawReadingAt(work, list,
				{end->x + Pixels(10), m_Options.ShowsGizmo ? end->y - Pixels(36) : end->y + Pixels(10)},
				std::format("{} | {}", SizeText(m_Now.Choice->Cells, m_Now.ChoiceGrid().Cell() / cell), size));
	}
	if (m_Now.Choice)
	{
		const std::array<dvec3, 4> corners = CornersOf(m_Now.ChoiceGrid(), m_Now.Choice->Cells);
		if (const std::optional<ImVec2> at = work.OnScreen((corners[0] + corners[2]) * 0.5))
			NamePlace(*at, "Chosen Cells");
	}
}

const char* CubeGridTool::Help() const
{
	if (m_Drag == Drag::Pull)
		return "Move: out or in, by whole cells. Esc: back as it was";
	if (m_IsTaking)
		return "Click a mesh that was made here: the grid takes its place. Esc: leave it as it is";
	if (m_Now.HasCorners)
		return m_Now.Marked
				   ? "E, Q or drag: the chosen corners go out or in. Z: apply it. Esc: as it was before"
				   : "Click a corner or a side, or drag a box: choose them. Shift: more. Z: apply it. Esc: as it "
					 "was before";
	if (m_Now.Choice)
		return "E: pull out. Q: push in. Ctrl+drag: either. Shift+click: choose up to there. Ctrl+E, Ctrl+Q: larger, "
			   "smaller cells. Z: corners. Enter: accept";
	return "Click a cell, or drag over several: choose them. Ctrl+E, Ctrl+Q: larger, smaller cells. Ctrl+middle click: "
		   "put the grid there. Esc: end";
}

// --- the panel ---

void CubeGridTool::DrawSettings(ModelWork& work, SettingRows& rows)
{
	if (rows.Section("CubeGrid"))
	{
		const bool isChosen = m_Now.Choice.has_value(), isWhole = isChosen && !m_Now.HasCorners,
				   pulls = isChosen && (!m_Now.HasCorners || m_Now.Marked);
		const RowButton buttons[] = {
			{"Pull", Icon::Plus, "E",
				"The chosen cells come out by as many as Blocks per Step says, and stay chosen. By mouse: Ctrl+drag",
				false, pulls},
			{"Push", Icon::Minus, "Q", "They go in: what was built is lost there. By mouse: Ctrl+drag", false, pulls},
			{"Slide Forward", Icon::Up, "Shift+E", "The choice goes a cell on, and nothing is changed", false, isWhole},
			{"Slide Back", Icon::Down, "Shift+Q", "The choice goes a cell back, and nothing is changed", false,
				isWhole},
			{"Flip", Icon::Flip, "T", "The same cells, seen from the other side: Pull then goes the other way", false,
				isWhole},
			{"Corner Mode", Icon::Vertex, "Z",
				"Only the corners that are chosen are pulled and pushed: ramps, wedges, roofs\n"
				"Z again applies it, Esc leaves all as it was",
				m_Now.HasCorners, isChosen}};
		const RowButton more[] = {{"Reset from a Shape", Icon::Target, "",
									  "The grid takes the place of a mesh that was made here: click it", m_IsTaking},
			{"Accept and Start New", Icon::Check, "",
				"What is built becomes a thing of its own; the grid stays, and the next one is begun", false,
				IsReady() || m_Thing}};
		switch (rows.Buttons(buttons))
		{
		case 0:
			Pull(work, m_Options.Blocks);
			break;
		case 1:
			Pull(work, -m_Options.Blocks);
			break;
		case 2:
			Slide(1);
			break;
		case 3:
			Slide(-1);
			break;
		case 4:
			Flip();
			break;
		case 5:
			SetCorners(work, !m_Now.HasCorners);
			break;
		default:
			break;
		}
		const int pressed = rows.Buttons(more, 1);
		if (pressed == 0)
		{
			SetCorners(work, false);
			m_IsTaking = !m_IsTaking;
		}
		else if (pressed == 1)
			m_WantsNext = true;
	}
	if (rows.Section("Grid"))
	{
		rows.Switch("Show Grid", m_Options.ShowsGrid, {.Note = "Its lines, round the chosen cells", .Standard = 1});
		if (bool isOn = m_Options.ShowsGizmo; rows.Switch("Show Gizmo", isOn,
				{.Note = "R: arrows and rings at the grid's origin. What is built stays where it is", .Standard = 0}))
			ShowGizmo(work, isOn);
		const auto isNew = [](const Edit& edit) { return edit.IsChanged || edit.IsTakenBack; };
		const auto place = [&](const Grid& to) // What is chosen goes along.
		{
			SetCorners(work, false);
			m_Now.Lattice = to;
			m_Now.IsPlaced = true;
		};
		Grid to = m_Now.Lattice;
		if (isNew(rows.Place("Position", to.At,
				{.Low = -1e6,
					.High = 1e6,
					.Unit = "m",
					.Note = "Where the grid begins\nCtrl+middle click in the viewport puts it on a surface"})))
			place(to);
		if (m_DegreesOf != m_Now.Lattice.Turn)
		{
			m_DegreesOf = m_Now.Lattice.Turn;
			m_Degrees = glm::round(dvec3(ToEulerDegrees(PlaceOf(m_Now.Lattice).Rotation)) * 1000.0) / 1000.0;
		}
		if (isNew(rows.Place("Rotation", m_Degrees, {.Step = 0.5, .Unit = "°", .Note = "It turns round its Position"})))
		{
			BringNear(work); // Else what is chosen would fly away.
			to = m_Now.Lattice;
			const quat turn = FromEulerDegrees(vec3(m_Degrees));
			to.Turn = m_DegreesOf = TurnOf(dvec3(turn * vec3(1, 0, 0)), dvec3(turn * vec3(0, 1, 0)));
			place(to);
		}
		// While a number is dragged, what is chosen is always taken from where it was before.
		const auto resize = [&](const Grid& sizes)
		{
			if (std::optional<CubeState> next = Resized(Last(), sizes))
				m_Now = std::move(*next);
		};
		const std::string cell = std::format(" ({})", LengthText(m_Now.Lattice.Cell()));
		to = m_Now.Lattice;
		if (isNew(rows.Whole("Grid Power", to.Power,
				{.Low = 0,
					.High = Grid::Powers - 1,
					.HasBar = true,
					.Unit = cell.c_str(),
					.Note = "How large a cell is\nCtrl+E: larger, Ctrl+Q: smaller",
					.Standard = to.IsDoubling ? 5.0 : 6.0})))
			resize(to);
		to = m_Now.Lattice;
		if (double base = to.Base * 100; isNew(rows.Number("Block Base Size", base,
				{.Low = 0.1,
					.High = 100,
					.Step = 0.01,
					.Unit = "cm",
					.Note = "The smallest cell, which is doubled over and over",
					.Standard = 3.125,
					.IsEnabled = to.IsDoubling})))
		{
			to.Base = base / 100;
			resize(to);
		}
		if (bool isOn = to.IsDoubling; rows.Switch("Power of Two Sizes", isOn,
				{.Note = "On: each cell is twice as large as the one before\nOff: 1, 2, 5, 10, 20, 50 ... centimetres",
					.Standard = 1}))
			Regrid(work, WithSizes(m_Now.Lattice, isOn));
	}
	if (!rows.Section("Options"))
		return;
	static constexpr RowChoice s_Sides[] = {{"Outside by Face", "The cell that stands on the surface"},
		{"Inside by Face", "The cell behind the surface"},
		{"Outside by View", "The cell before the surface, as you look at it"},
		{"Inside by View", "The cell beyond it, as you look at it"}};
	rows.Whole("Blocks per Step", m_Options.Blocks,
		{.Low = 1, .High = 64, .Note = "How many cells E and Q go at once", .Standard = 1});
	rows.Switch("Crosswise Diagonal", m_Options.IsCrosswise,
		{.Note = "A face that the corners bend is folded along its other diagonal", .Standard = 0});
	rows.Switch("Keep Side Groups", m_Options.KeepsSides,
		{.Note = "A side that goes on in the plane of the one beside it stays one face with it", .Standard = 1});
	rows.Switch("Hit Unrelated Geometry", m_Options.HitsOthers,
		{.Note = "Cells can be chosen on everything in the scene\nOff: only on what is built here, and on the grid's "
				 "ground",
			.Standard = 1});
	rows.Switch("Hit Grid Plane if Closer", m_Options.HitsPlaneIfCloser,
		{.Note = "The grid's ground is chosen on even where something lies behind it", .Standard = 0});
	rows.Choice("Selection Side", m_Options.Side, s_Sides,
		{.Note = "Which cell is meant where a surface is pointed at", .Standard = 0});
	rows.Number("Plane Tolerance", m_Options.Tolerance,
		{.Low = 0,
			.High = 1,
			.Step = 0.001,
			.Note = "How far off a plane of the grid a surface may lie and still count as on it, in cells",
			.Standard = 0.01});
}

} // namespace

EntityId FindCubeGridThing(const Workspace& workspace)
{
	const std::vector<EntityId> selected = workspace.Selected();
	const World& world = workspace.Edited.Scene();
	const Entity entity = selected.size() == 1 ? world.Find(selected[0]) : Entity::None;
	const EditableMesh* mesh = entity == Entity::None ? nullptr : world.TryGet<EditableMesh>(entity);
	return mesh && !mesh->Content->IsEmpty() && IsClosed(*mesh->Content) ? selected[0] : EntityId();
}

std::unique_ptr<ModelTool> MakeCubeGridTool(ModelWork& work)
{
	return std::make_unique<CubeGridTool>(work);
}

} // namespace Engine::Editor::Ui
