// Extract Spline and Mesh Splines: lines that are taken from a mesh's edges, and lines that are filled.
#include "Editor/Window/Modelling/DrawParts.h"
#include "Engine/World/Transform.h"

#include <algorithm>
#include <format>
#include <set>

namespace Engine::Editor::Ui
{

namespace
{

using namespace Modelling;

// --- Extract Spline ---

struct ExtractOptions // Stay from one to the next.
{
	LineOptions How;
	bool AreApart = false;
	bool operator==(const ExtractOptions&) const = default;
};

using FaceOfMesh = std::pair<size_t, uint32_t>; // The mesh in the tool's list, and the group.

struct ExtractState
{
	ShapeLook Look;
	ExtractOptions Options;
	std::set<FaceOfMesh> Faces; // None: all.
	bool operator==(const ExtractState&) const = default;
};

class ExtractTool final : public DrawnTool<ExtractState>
{
public:
	explicit ExtractTool(ModelWork& work)
	{
		m_Now.Options = work.Kept<ExtractOptions>();
		const World& world = work.Shared.Edited.Scene();
		for (const EntityId id : work.Shared.Selected())
		{
			const Entity entity = world.Find(id);
			const EditableMesh* mesh = world.TryGet<EditableMesh>(entity);
			if (mesh && !mesh->Content->IsEmpty())
				m_Meshes.push_back({mesh->Content, dmat4(WorldMatrix(world, entity))});
		}
	}

	void DrawSettings(ModelWork&, SettingRows& rows) override
	{
		if (!rows.Section("Extract Spline"))
			return;
		LineOptions& how = m_Now.Options.How;
		rows.Reading("Faces", m_Now.Faces.empty() ? "All" : std::format("{} chosen", m_Now.Faces.size()),
			{.Note = "Click faces in the viewport to take only their edges"});
		rows.Switch("Between Faces", how.Between, {.Note = "Edges with another face beyond them", .Standard = 1});
		rows.Switch("Open Edges", how.Open, {.Note = "Edges with nothing beyond them", .Standard = 1});
		rows.Switch("Smooth", how.IsRound,
			{.Note = "Lines that run roundly through the points, not straight from one to the next", .Standard = 0});
		rows.Number("Sharp Angle", how.Kink,
			{.Low = 0,
				.High = 180,
				.Step = 1,
				.Unit = "°",
				.Note = "Corners that bend more than this stay sharp",
				.Standard = 30,
				.IsEnabled = how.IsRound});
		rows.Switch("One by One", m_Now.Options.AreApart,
			{.Note = "Each line becomes an item of its own in the scene", .Standard = 0});
		if (!m_Thing)
			rows.Note(
				"There is no such edge. An edge is where two faces meet: a mesh whose faces are one (Faces: One) has "
				"none.");
	}
	uint8_t Parts() const override { return 0; }
	bool Escape(ModelWork&) override
	{
		if (m_Now.Faces.empty())
			return false;
		m_Now.Faces.clear();
		return true;
	}
	const char* Help() const override
	{
		return "Click a face: only its edges, and those of others that are clicked. Click beside it: all again. Enter: "
			   "accept, Esc: end";
	}

protected:
	bool Work(ModelWork& work) override
	{
		work.Kept<ExtractOptions>() = m_Now.Options;
		m_Hot.reset();
		if (work.IsFree && work.IsOver)
		{
			m_Hot = FaceAt(work);
			if (work.IsPressed && !m_Hot)
				m_Now.Faces.clear();
			else if (work.IsPressed && !m_Now.Faces.insert(*m_Hot).second)
				m_Now.Faces.erase(*m_Hot);
		}
		if (m_Made && *m_Made == m_Now)
			return true;
		m_Made = m_Now;
		m_Lines.clear();
		m_Drawn.clear();
		for (size_t i = 0; i < m_Meshes.size(); i++)
		{
			std::vector<uint32_t> groups;
			for (const auto& [mesh, group] : m_Now.Faces)
				if (mesh == i)
					groups.push_back(group);
			if (!m_Now.Faces.empty() && groups.empty())
				continue;
			for (Spline& line : LinesOf(*m_Meshes[i].Content, m_Now.Options.How, groups))
			{
				Transform(line, m_Meshes[i].Place);
				m_Drawn.push_back(LineOf(line, 0.01));
				m_Lines.push_back(std::move(line));
			}
		}
		m_Thing = ThingOf(m_Lines);
		return true;
	}
	void See(ModelWork&, Sketch& sketch) override
	{
		for (size_t i = 0; i < m_Lines.size(); i++)
			sketch.Line(m_Drawn[i], m_Lines[i].IsClosed, s_DrawnInk, 3, 0.45f);
		for (size_t i = 0; i < m_Meshes.size(); i++)
			for (const EditTriangle& triangle : m_Meshes[i].Content->Triangles)
			{
				const FaceOfMesh face{i, triangle.Group};
				const bool isChosen = m_Now.Faces.contains(face);
				if (!isChosen && m_Hot != face)
					continue;
				const auto at = [&](int corner)
				{ return dvec3(m_Meshes[i].Place * dvec4(m_Meshes[i].Content->Points[triangle.At[corner]], 1)); };
				sketch.Face({at(0), at(1), at(2), at(2)},
					isChosen ? IM_COL32(46, 134, 236, 90) : IM_COL32(255, 255, 255, 40), 0);
			}
	}
	std::vector<ToolOutcome::Thing> Results() const override
	{
		if (!m_Now.Options.AreApart)
			return {*m_Thing};
		std::vector<ToolOutcome::Thing> things;
		for (const Spline& line : m_Lines)
			if (std::optional<ToolOutcome::Thing> thing = ThingOf(std::vector{line}))
				things.push_back(std::move(*thing));
		return things;
	}

private:
	std::optional<FaceOfMesh> FaceAt(const ModelWork& work) const
	{
		// What stands before it is in the way.
		const std::optional<ModelWork::Spot> first = work.SurfaceOn(work.From, work.Way);
		double nearest = first ? glm::length(first->At - work.From) + 0.02 : 1e9;
		std::optional<FaceOfMesh> face;
		for (size_t i = 0; i < m_Meshes.size(); i++)
		{
			const dmat4 back = glm::inverse(m_Meshes[i].Place);
			const std::optional<MeshHit> hit =
				FindHit(*m_Meshes[i].Content, dvec3(back * dvec4(work.From, 1)), dvec3(back * dvec4(work.Way, 0)));
			if (!hit || hit->Distance >= nearest)
				continue;
			nearest = hit->Distance;
			face = FaceOfMesh{i, m_Meshes[i].Content->Triangles[hit->Triangle].Group};
		}
		return face;
	}

	struct PlacedMesh
	{
		Shared<EditMesh> Content;
		dmat4 Place;
	};
	std::vector<PlacedMesh> m_Meshes;
	std::optional<FaceOfMesh> m_Hot;
	std::vector<Spline> m_Lines; // In the world.
	std::vector<std::vector<dvec3>> m_Drawn;
	std::optional<ExtractState> m_Made;
};

// --- Mesh Splines ---

constexpr RowChoice s_Fills[] = {{"Flat", "The inside of closed lines. One within another is a hole"},
	{"Tube", "Round each line"}, {"Ribbon", "A band along each line"}};

struct FillingOptions // Stay from one to the next.
{
	FillOptions How{.Kind = FillKind::Tube, .Radius = 0.1, .Sides = 16};
	bool KeepsLines = true;
	bool operator==(const FillingOptions&) const = default;
};

struct FillState
{
	ShapeLook Look;
	FillingOptions Options;
	bool operator==(const FillState&) const = default;
};

class FillTool final : public DrawnTool<FillState>
{
public:
	explicit FillTool(ModelWork& work)
		: m_Lines(SelectedLines(work))
	{
		m_Now.Options = work.Kept<FillingOptions>();
		FillKind& kind = m_Now.Options.How.Kind;
		if (std::ranges::all_of(m_Lines, [](const SelectedLine& line) { return line.Line.IsClosed; }))
			kind = FillKind::Flat;
		else if (kind == FillKind::Flat)
			kind = FillKind::Tube;
		// Only what is nothing but lines may go with them.
		const World& world = work.Shared.Edited.Scene();
		for (const SelectedLine& line : m_Lines)
		{
			const Entity entity = world.Find(line.Thing);
			if (std::ranges::find(m_Gone, line.Thing) == m_Gone.end() && world.ChildrenOf(entity).empty() &&
				world.ComponentsOf(entity).size() == 2)
				m_Gone.push_back(line.Thing);
		}
	}

	void DrawSettings(ModelWork&, SettingRows& rows) override
	{
		if (!rows.Section("Mesh Splines"))
			return;
		FillOptions& how = m_Now.Options.How;
		rows.Choice("Fill", how.Kind, s_Fills);
		if (how.Kind == FillKind::Flat)
			rows.Number("Thickness", how.Thickness,
				{.Low = 0, .High = 1000, .Unit = "m", .Note = "0: only the surface", .Standard = 0});
		if (how.Kind == FillKind::Tube)
		{
			rows.Number("Radius", how.Radius, {.Low = 0.005, .High = 100, .Step = 0.01, .Unit = "m", .Standard = 0.1});
			rows.Whole("Sides", how.Sides, {.Low = 3, .High = 64, .Note = "4: a square beam", .Standard = 16});
		}
		if (double width = how.Radius * 2;
			how.Kind == FillKind::Ribbon &&
			rows.Number("Width", width, {.Low = 0.01, .High = 200, .Unit = "m", .Standard = 0.2}).IsChanged)
			how.Radius = width / 2;
		rows.Number("Tolerance", how.Within,
			{.Low = 0.001,
				.High = 1,
				.Step = 0.001,
				.Unit = "m",
				.Note = "How far its pieces may lie from the line. Less makes more of them",
				.Standard = 0.01});
		rows.Switch("Keep Lines", m_Now.Options.KeepsLines,
			{.Note = "Off: the lines go when it is accepted", .Standard = 1, .IsEnabled = !m_Gone.empty()});
	}
	uint8_t Parts() const override { return Painted | Pivoted | Faced; }
	const char* Help() const override
	{
		return "Choose in the panel how the lines are filled. Enter: accept, Esc: end";
	}

protected:
	bool Work(ModelWork& work) override
	{
		work.Kept<FillingOptions>() = m_Now.Options;
		if (m_Made && *m_Made == m_Now)
			return true;
		m_Made = m_Now;
		std::vector<Spline> lines;
		for (const SelectedLine& line : m_Lines)
			lines.push_back(line.Line);
		const FillKind kind = m_Now.Options.How.Kind;
		SetMesh(Fill(lines, m_Now.Options.How, Making()), Sheet{},
			kind == FillKind::Tube     ? "Tube"
			: kind == FillKind::Ribbon ? "Ribbon"
									   : "Surface");
		return true;
	}
	void See(ModelWork&, Sketch& sketch) override
	{
		for (const SelectedLine& line : m_Lines)
			sketch.Line(LineOf(line.Line, 0.01), line.Line.IsClosed, s_DrawnInk, 2, 0.4f);
	}
	std::vector<EntityId> Gone() const override { return m_Now.Options.KeepsLines ? std::vector<EntityId>() : m_Gone; }

private:
	std::vector<SelectedLine> m_Lines;
	std::vector<EntityId> m_Gone; // That can go.
	std::optional<FillState> m_Made;
};

} // namespace

std::unique_ptr<ModelTool> MakeExtractTool(ModelWork& work)
{
	return std::make_unique<ExtractTool>(work);
}

std::unique_ptr<ModelTool> MakeFillTool(ModelWork& work)
{
	return std::make_unique<FillTool>(work);
}

} // namespace Engine::Editor::Ui
