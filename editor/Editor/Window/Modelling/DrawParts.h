#pragma once
// What the drawing tools share: the plane one draws on with its grid, points that are put there and dragged, what is
// seen of it, and how what comes of it gets into the scene.
#include "Editor/Modelling/MeshTools.h"
#include "Editor/Window/Modelling/ModelTool.h"

namespace Engine::Editor::Ui
{

// A plane. The x of what is drawn goes to the right, its y ahead, and up is away from it.
struct Sheet
{
	dvec3 At{0.0};
	dvec3 Right{1, 0, 0}, Up{0, 1, 0}, Ahead{0, 0, -1};
	bool operator==(const Sheet&) const = default;

	dvec3 Place(const dvec2& flat, double height = 0) const
	{
		return At + Right * flat.x + Ahead * flat.y + Up * height;
	}
	dvec2 Flat(const dvec3& place) const { return {glm::dot(place - At, Right), glm::dot(place - At, Ahead)}; }
	std::optional<dvec2> UnderPointer(const ModelWork& work) const; // None: it is beside it.
	// Without a perspective one may see it from its edge, as a line: then nothing on it can be pointed at.
	bool IsEdgeOn(const ModelWork& work) const;
	// How high over a point of it the pointer is. None: one looks along that height.
	std::optional<double> HeightAt(const dvec2& flat, const ModelWork& work) const;
	// Of a mesh that is made on it, with x to the right, y up and z back.
	Placement PlaceOf(const dvec3& local) const;
	dvec3 ToLocal(const dvec3& place) const
	{
		return {glm::dot(place - At, Right), glm::dot(place - At, Up), -glm::dot(place - At, Ahead)};
	}
};
// Square to a direction. Its x and y are the world's where it lies along them, counted from the world's zero.
Sheet SquareTo(const dvec3& at, const dvec3& up);
Sheet SheetOn(const ModelWork::Spot& spot); // The same. What is almost level or upright is made so.
struct UnderPointer
{
	Sheet On;
	dvec3 At{0.0};
};
// A surface, or the plane at the height for new things. Where that is seen from its edge, one that faces the eye.
std::optional<UnderPointer> FindUnderPointer(const ModelWork& work);
// A drawing keeps to the grid whether the handles snap or not. 0 while Ctrl is held.
double CellOf(const ModelWork& work);
double GridStep(const ModelWork& work);
dvec2 Snapped(const dvec2& place, double step);
// For a result without a height: a little over what it was drawn on, or the two would flicker in one another.
Sheet LaidOn(const ModelWork& work, Sheet on, const EditMesh& mesh);

// What is seen of a tool in the scene, gathered in every picture. Widths are in points.
class Sketch
{
public:
	Sketch(const ModelWork& work, ToolPreview& preview)
		: m_Work(work),
		  m_Preview(preview)
	{
	}
	void Line(const dvec3& from, const dvec3& to, ImU32 color, float width = 2, float behind = 0.35f);
	void Line(std::span<const dvec3> points, bool isClosed, ImU32 color, float width = 2, float behind = 0.35f);
	void Face(const std::array<dvec3, 4>& corners, ImU32 color, float behind = 0.35f);
	void Mesh(const EditMesh& mesh, const Sheet& on, ImU32 color);
	void Grid(const Sheet& on, const dvec2& round);              // It fades out round a point.
	void Cross(const Sheet& on, const dvec3& at, double points); // So large to each side.
	void Axis(const dvec3& at, const dvec3& along);

private:
	const ModelWork& m_Work;
	ToolPreview& m_Preview;
};
inline constexpr ImU32 s_DrawnInk = IM_COL32(98, 172, 255, 255), s_NextInk = IM_COL32(235, 240, 246, 220);

// Over the picture. `name`: for tests.
void DrawPoint(ImDrawList* list, ImVec2 at, bool isHot, const std::string& name, bool isLesser = false);
std::string Sentence(std::string text); // As the messages of errors begin small.

struct Drawing // A line of points on a sheet.
{
	Sheet On;
	bool IsPlaced = false; // The sheet stays where it is.
	std::vector<dvec2> Points;
	bool IsClosed = false, HasEnded = false; // No more points are added.
	bool operator==(const Drawing&) const = default;
};

// Puts them there and drags them.
class Pen
{
public:
	struct Rules
	{
		size_t Least = 2, Most = 1000;
		bool Closes = true;        // By a click on the first.
		bool AlwaysCloses = false; // However it ends.
		bool IsRound = false;      // The first is the middle of a circle, and the second lies on it.
	};
	bool Use(const ModelWork& work, Drawing& drawing, const Rules& rules); // True: it was ended just now.
	static bool End(Drawing& drawing, const Rules& rules);                 // False: there are too few.
	bool Escape(Drawing& drawing);                                         // What is dragged goes back.
	void Show(const ModelWork& work, const Drawing& drawing, Sketch& sketch, bool hasLine = true) const;
	// The points, and how long and at which angle.
	void DrawOver(const ModelWork& work, const Drawing& drawing, ImDrawList* list, bool hasReading = true) const;

	std::optional<dvec2> Next() const { return m_Next; } // Where a click would put one.
	const Sheet& SheetOf(const Drawing& drawing) const { return drawing.IsPlaced ? drawing.On : m_Over; }
	bool IsBusy() const { return m_Held >= 0; }

private:
	bool DragHeld(const ModelWork& work, Drawing& drawing, const Rules& rules, const std::optional<dvec2>& at);
	bool Put(const ModelWork& work, Drawing& drawing, const Rules& rules, const Sheet& on, const dvec2& at);

	Sheet m_Over; // Under the pointer, before there is a first point.
	std::optional<dvec2> m_Next;
	int m_Held = -1, m_Hot = -1;
	bool m_IsMoving = false;
	std::vector<dvec2> m_Before;
	ImVec2 m_PressedAt{};
};

// A mesh that was made on a sheet, moved so that it is placed by its pivot. `middle`: the point that is taken for its
// middle, seen from above; else its own.
ToolOutcome::Thing ThingOf(
	EditMesh mesh, const Sheet& on, const ShapeLook& look, const char* name, std::optional<dvec3> middle = {});
// Lines in the world. They stand at the foot of their middle.
std::optional<ToolOutcome::Thing> ThingOf(std::vector<Spline> lines);

// The lines of what is selected, in the world.
struct SelectedLine
{
	EntityId Thing;
	Spline Line;
};
std::vector<SelectedLine> SelectedLines(const ModelWork& work);
void Transform(Spline& line, const dmat4& by);

// What all of them have. A tool's State is all that its steps bring back.
template <class State>
class DrawnTool : public SteppedTool<State>
{
public:
	bool IsReady() const override { return m_Thing.has_value(); }
	ToolOutcome Finish(ModelWork&) override
	{
		std::string label = "Make " + m_Thing->Name;
		label[5] = static_cast<char>(std::tolower(label[5]));
		return {.Label = std::move(label), .Things = Results(), .Gone = Gone()};
	}
	void DrawOver(ModelWork& work, ImDrawList* list) override
	{
		const Sheet* on = DrawsOn();
		if (on && on->IsEdgeOn(work))
			DrawRemark(work, list, "The plane it is drawn on is seen from its edge here. Turn the view to go on");
		else if (!m_Remark.empty())
			DrawRemark(work, list, m_Remark);
	}

protected:
	virtual void See(ModelWork& work, Sketch& sketch) = 0;
	virtual const Sheet* DrawsOn() const { return nullptr; } // While points are put on one or dragged there.
	virtual std::vector<ToolOutcome::Thing> Results() const { return {*m_Thing}; }
	virtual std::vector<EntityId> Gone() const { return {}; } // What goes when it is accepted.

	Modelling::MakeOptions Making() const
	{
		return {.Faces = this->m_Now.Look.Faces, .UvMetres = this->m_Now.Look.UvMetres};
	}
	// What would be accepted, or why there is none.
	void SetMesh(Result<Modelling::Made> made, const Sheet& on, const char* name, std::optional<dvec3> middle = {})
	{
		m_Thing.reset();
		m_Remark = made ? made->Remark : Sentence(made.GetError().Message);
		if (made && !made->Mesh.IsEmpty())
			m_Thing = ThingOf(std::move(made->Mesh), on, this->m_Now.Look, name, middle);
	}

	std::optional<ToolOutcome::Thing> m_Thing;
	std::string m_Remark;

private:
	void Show(ModelWork& work, ToolPreview& preview) final
	{
		if (m_Thing && !m_Thing->Mesh->IsEmpty())
			preview.Bodies.push_back({{m_Thing->Mesh}, {.Materials = m_Thing->Materials}, ToMatrix(m_Thing->Place)});
		Sketch sketch(work, preview);
		See(work, sketch);
	}
};

std::unique_ptr<ModelTool> MakePolygonTool(ModelWork& work);
std::unique_ptr<ModelTool> MakePathTool(ModelWork& work);
std::unique_ptr<ModelTool> MakeRevolveTool(ModelWork& work, bool isOfLines);
std::unique_ptr<ModelTool> MakeSplineTool(ModelWork& work);
std::unique_ptr<ModelTool> MakeExtractTool(ModelWork& work);
std::unique_ptr<ModelTool> MakeFillTool(ModelWork& work);

} // namespace Engine::Editor::Ui
