// The ten bodies by measures: one follows the pointer over what is there, a click puts it down, and until it is
// accepted it can be moved, turned and changed.
#include "Editor/Modelling/MeshTools.h"
#include "Editor/Window/Modelling/ModelTool.h"

#include <cmath>

namespace Engine::Editor::Ui
{

namespace
{

using namespace Modelling;

struct KeptForm // As long as the editor runs.
{
	std::vector<double> Values;
	double Turn = 0;
};
using KeptForms = std::array<KeptForm, static_cast<size_t>(Form::Count)>;

struct FormState
{
	ShapeLook Look;
	bool IsDown = false;
	dvec3 Foot{0.0}; // Where the middle of its base stands, whatever its pivot is.
	glm::dquat Turned{1, 0, 0, 0};
	double Turn = 0; // Round its own upright, in degrees. It is counted into `Turned`.
	std::vector<double> Values;
	bool operator==(const FormState&) const = default;
};

glm::dquat TurnRoundUp(double degrees)
{
	return glm::angleAxis(glm::radians(degrees), dvec3(0, 1, 0));
}

glm::dquat TurnUpTo(const dvec3& way)
{
	if (way.y > 1 - 1e-12)
		return {1, 0, 0, 0};
	if (way.y < -1 + 1e-12)
		return glm::angleAxis(glm::pi<double>(), dvec3(1, 0, 0));
	return glm::angleAxis(std::acos(way.y), glm::normalize(glm::cross(dvec3(0, 1, 0), way)));
}

class FormTool final : public SteppedTool<FormState>
{
public:
	FormTool(Form form, ModelWork& work)
		: m_Form(form)
	{
		const KeptForm& kept = KeptIn(work);
		m_Now.Values = kept.Values.empty() ? StandardOf(form) : kept.Values;
		m_Now.Turn = kept.Turn;
	}

	void DrawSettings(ModelWork&, SettingRows& rows) override
	{
		if (!rows.Section(Text().Name))
			return;
		const std::span<const Measure> measures = MeasuresOf(m_Form);
		for (size_t i = 0; i < measures.size(); i++)
			if (DoesCount(m_Form, m_Now.Values, i))
				DrawMeasure(rows, measures[i], m_Now.Values[i]);
		if (const std::string remark = RemarkOf(m_Form, m_Now.Values); !remark.empty())
			rows.Note(remark);
		const double before = m_Now.Turn;
		if (rows.Number("Rotation", m_Now.Turn,
					{.Low = -360,
						.High = 360,
						.Step = 1,
						.Unit = "°",
						.Note = "How far it is turned round its own upright",
						.Standard = 0})
				.IsChanged)
			m_Now.Turned = glm::normalize(m_Now.Turned * TurnRoundUp(m_Now.Turn - before));
	}

	bool IsReady() const override { return m_Now.IsDown && !m_Mesh->IsEmpty(); }
	bool IsWorthKeeping() const override { return IsReady(); }
	ToolOutcome Finish(ModelWork& work) override
	{
		Build(work);
		std::string label = std::string("Make ") + Text().Name;
		label[5] = static_cast<char>(std::tolower(label[5]));
		return {.Label = std::move(label),
			.Things = {{.Name = Text().Name, .Place = Place(), .Mesh = m_Mesh, .Materials = {m_Now.Look.Material}}}};
	}
	bool WantsNext() override { return std::exchange(m_WantsNext, false); }
	void BeginNext(ModelWork& work) override
	{
		m_Now.IsDown = false;
		m_IsFound = false;
		SteppedTool::BeginNext(work);
	}
	ToolHandle* Handle() override { return m_Now.IsDown ? &m_Handle : nullptr; }
	const char* Help() const override
	{
		return m_Now.IsDown ? "Move it with the gizmo or change its measures. Enter: accept, Esc: throw it away"
							: "Click: put it down. Shift+Click: and go on with the next. Ctrl: the other way round "
							  "with snapping. Esc: end";
	}

protected:
	bool Work(ModelWork& work) override
	{
		if (m_Now.IsDown && !(m_Handle == m_Shown)) // The gizmo moved it.
		{
			m_Now.Turned = glm::normalize(glm::dquat(m_Handle.Place.Rotation));
			m_Now.Foot = Clean(dvec3(m_Handle.Place.Position)) + m_Now.Turned * dvec3(0, m_Low, 0);
		}
		if (!m_Now.IsDown && ((work.IsFree && work.IsOver) || !m_IsFound))
			Follow(work);
		Build(work);
		if (!m_Now.IsDown)
			Settle(); // What was changed before it is put down is no step.
		if (!m_Now.IsDown && m_IsFound && work.IsPressed)
		{
			m_Now.IsDown = true;
			m_WantsNext = work.HasShift();
		}
		KeptIn(work) = {m_Now.Values, m_Now.Turn};
		const bool isHeld = m_Handle.IsHeld;
		m_Handle = {.Place = Place(), .IsHeld = isHeld};
		m_Shown = m_Handle;
		return !isHeld && !m_WantsNext;
	}

	void Show(ModelWork&, ToolPreview& preview) override
	{
		if (m_IsFound && !m_Mesh->IsEmpty())
			preview.Bodies.push_back({{m_Mesh}, {.Materials = {m_Now.Look.Material}}, ToMatrix(Place())});
	}
	void WhenTaken(ModelWork& work) override
	{
		Build(work);
		m_Handle = m_Shown = {.Place = Place()}; // That was not the gizmo.
	}

private:
	const ToolText& Text() const { return TextOf(static_cast<ToolId>(m_Form)); }
	KeptForm& KeptIn(ModelWork& work) const { return work.Kept<KeptForms>()[static_cast<size_t>(m_Form)]; }
	Placement Place() const
	{
		return {vec3(Clean(m_Now.Foot - m_Now.Turned * dvec3(0, m_Low, 0))), quat(m_Now.Turned)};
	}

	static void DrawMeasure(SettingRows& rows, const Measure& measure, double& value)
	{
		RowLook look{.Low = measure.Min,
			.High = measure.Max,
			.Step = measure.Step,
			.Unit = measure.Kind == MeasureKind::Length  ? "m"
					: measure.Kind == MeasureKind::Angle ? "°"
														 : "",
			.Note = measure.Note,
			.Standard = measure.Standard};
		switch (measure.Kind)
		{
		case MeasureKind::Number:
		{
			int whole = static_cast<int>(value);
			if (rows.Whole(measure.Title, whole, look).IsChanged)
				value = whole;
			break;
		}
		case MeasureKind::Switch:
		{
			bool isOn = value != 0;
			if (rows.Switch(measure.Title, isOn, look))
				value = isOn;
			break;
		}
		case MeasureKind::Choice:
		{
			std::vector<RowChoice> choices;
			for (const char* name : measure.Choices)
				choices.push_back({name});
			int index = static_cast<int>(value);
			if (rows.Choice(measure.Title, index, choices, look))
				value = index;
			break;
		}
		default:
			rows.Number(measure.Title, value, look);
		}
	}

	// Its foot goes where the pointer shows a surface, or the plane at the height for new things.
	void Follow(const ModelWork& work)
	{
		ModelWork::Sight sight{work.From, work.Way};
		if (!work.IsOver) // The pointer was not there yet.
			sight = work.SightAt({(work.Low.x + work.High.x) / 2, (work.Low.y + work.High.y) / 2});
		const auto& [from, way] = sight;
		const double step = work.Step();
		dvec3 at{0.0}, up{0, 1, 0};
		bool isThere = false;
		double over = 0;
		if (work.Made.IsOnSurface)
			if (const std::optional<ModelWork::Spot> spot = work.SurfaceOn(from, way))
			{
				at = spot->At;
				up = spot->Normal;
				isThere = true;
				if (m_Form == Form::Rectangle || m_Form == Form::Disc)
					over = 0.01; // Else the two would flicker in one another.
			}
		if (!isThere)
		{
			const double height = work.Made.PlaneHeight(), distance = way.y != 0 ? (height - from.y) / way.y : -1;
			if (distance > 0 && distance <= 2000)
			{
				at = from + way * distance;
				at.y = height;
			}
			else if (!work.IsParallel())
				return;
			else // Seen from the side that plane is a line: beside what the view is turned round.
			{
				at = from + way * glm::dot(way, work.Center() - from);
				at.y = work.Made.IsOnSurface ? Snapped(at.y, step) : height;
			}
		}
		// Along the two axes of the world the surface lies along most; the third follows from the surface.
		if (step > 0)
		{
			const dvec3 lean = glm::abs(up);
			const int across = lean.y >= std::max(lean.x, lean.z) * 0.7 ? 1 : lean.x > lean.z ? 0 : 2;
			const double before = glm::dot(up, at);
			for (int i = 0; i < 3; i++)
				if (i != across)
					at[i] = Snapped(at[i], step);
			at[across] += (before - glm::dot(up, at)) / up[across];
		}
		m_Now.Foot = Clean(at + up * over);
		m_Now.Turned = (work.Made.IsOnSurface && work.Made.IsAligned ? TurnUpTo(up) : glm::dquat(1, 0, 0, 0)) *
					   TurnRoundUp(m_Now.Turn);
		m_IsFound = true;
	}

	void Build(const ModelWork&)
	{
		const MakeOptions how{m_Now.Look.Faces, m_Now.Look.Pivot, m_Now.Look.UvMetres};
		if (m_Built && m_Built->first == m_Now.Values && m_Built->second == m_Now.Look)
			return;
		EditMesh mesh = Make(m_Form, m_Now.Values, how);
		m_Low = 0;
		if (how.Pivot != PivotKind::Base)
		{
			// With that one y 0 is what it stands on, which need not be its lowest point: floating stairs.
			MakeOptions onBase = how;
			onBase.Pivot = PivotKind::Base;
			m_Low = BoxOf(mesh).Min.y - BoxOf(Make(m_Form, m_Now.Values, onBase)).Min.y;
		}
		m_Mesh = std::move(mesh);
		m_Built = {m_Now.Values, m_Now.Look};
	}

	Form m_Form;
	bool m_IsFound = false, m_WantsNext = false;
	Shared<EditMesh> m_Mesh;
	double m_Low = 0;                                                 // What it stands on, counted from its pivot.
	std::optional<std::pair<std::vector<double>, ShapeLook>> m_Built; // What the mesh was made from.
	ToolHandle m_Handle, m_Shown;
};

} // namespace

std::unique_ptr<ModelTool> MakeFormTool(Form form, ModelWork& work)
{
	return std::make_unique<FormTool>(form, work);
}

} // namespace Engine::Editor::Ui
