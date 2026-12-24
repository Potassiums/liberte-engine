#pragma once
// The tools of the Modelling Mode: what one is, what it has to work with, and what comes of it. What a tool does is
// only its own until it is accepted; then the Modeller runs the commands that put it into the scene.
#include "Editor/Modelling/Forms.h"
#include "Editor/View/ViewCamera.h"
#include "Editor/Window/SettingRows.h"
#include "Editor/Window/Workspace.h"
#include "Engine/Modelling/ModellingComponents.h"
#include "Engine/Render/Components.h"

#include <imgui_internal.h>

#include <any>
#include <map>
#include <typeindex>

namespace Engine::Editor::Ui
{

enum class ToolId : uint8_t
{
	Box, // The first ten in the order of Modelling::Form.
	Sphere,
	Cylinder,
	Capsule,
	Cone,
	Torus,
	Arrow,
	Rectangle,
	Disc,
	Stairs,
	CubeGrid,
	ExtrudePolygon,
	ExtrudePath,
	RevolvePath,
	RevolveSpline,
	DrawSpline,
	ExtractSpline,
	MeshSplines,
	None,
};
inline constexpr size_t s_ToolCount = static_cast<size_t>(ToolId::None);

struct ToolText
{
	const char* Name;
	Icon Look;
	const char* Note;
};
const ToolText& TextOf(ToolId tool);

// What everything new goes by. It stays from one tool to the next.
struct NewShape
{
	AssetId Material; // None: the grid that shows sizes.
	Modelling::FaceKind Faces = Modelling::FaceKind::Sides;
	Modelling::PivotKind Pivot = Modelling::PivotKind::Base;
	double UvMetres = 1;
	bool IsOnSurface = true; // Under the pointer; else at one height.
	bool IsAligned = false;  // Square to that surface, instead of upright.
	double Height = 0;

	double PlaneHeight() const { return IsOnSurface ? 0 : Height; } // Where no surface is.
};
// The part of it that is taken back with a tool's own steps.
struct ShapeLook
{
	AssetId Material;
	Modelling::FaceKind Faces = Modelling::FaceKind::Sides;
	Modelling::PivotKind Pivot = Modelling::PivotKind::Base;
	double UvMetres = 1;
	bool operator==(const ShapeLook&) const = default;

	static ShapeLook Of(const NewShape& made) { return {made.Material, made.Faces, made.Pivot, made.UvMetres}; }
	void To(NewShape& made) const
	{
		made.Material = Material;
		made.Faces = Faces;
		made.Pivot = Pivot;
		made.UvMetres = UvMetres;
	}
};
enum NewShapePart : uint8_t // What of it means something to a tool. The panel shows only that.
{
	Painted = 1, // The material, and how large its picture is.
	Placed = 2,  // On the surface or at a height.
	Aligned = 4,
	Pivoted = 8,
	Faced = 16,
	AllParts = 31,
};

using ToolMemory = std::map<std::type_index, std::any>;

// What a tool gets in every picture.
struct ModelWork
{
	Workspace& Shared;
	NewShape& Made;
	ToolMemory& Memory;
	ViewPicture Seen;
	ImVec2 Low, High; // Where the picture is in the window.
	// As it is seen now, until the next command changes it. Null: nobody has it yet.
	const RenderScene* Scene = nullptr;
	EntityId Hidden;              // What the tool shows in its own way, so it is no surface either.
	bool IsOver = false;          // The pointer is over the picture, and over no button there.
	bool IsFree = false;          // The mouse is the tool's: neither the handles nor the view have it.
	bool IsPressed = false;       // The left button went down just now, for the tool,
	bool IsDoubleClicked = false; // for the second time,
	bool IsHeld = false;          // is still down,
	bool IsReleased = false;      // was let go just now.
	dvec3 From{0.0};              // The pointer's line of sight.
	dvec3 Way{0, 0, -1};          // One metre long.

	bool HasCtrl() const { return ImGui::GetIO().KeyCtrl; }
	bool HasShift() const { return ImGui::GetIO().KeyShift; }

	struct Sight
	{
		dvec3 From, Way;
	};
	Sight SightAt(ImVec2 screen) const;
	dvec3 WayTo(const dvec3& place) const; // Of the line of sight that meets it.
	bool IsParallel() const { return Seen.Eye.Lens.Kind == Projection::Orthographic; }
	std::optional<ImVec2> OnScreen(const dvec3& place) const; // None: behind the eye.
	double MetresPerPoint(const dvec3& place) const;          // For things that are as large wherever they stand.
	bool IsNearPointer(const dvec3& place, float points = 9) const;
	dvec3 Center() const; // What the view is turned around.
	// What the pointer snaps to, as the handles do: while snapping is on, and with Ctrl the other way round. 0:
	// nothing.
	double Step() const;

	struct Spot
	{
		dvec3 At, Normal;
	};
	std::optional<Spot> SurfaceOn(const dvec3& from, const dvec3& way) const; // The first one, seen from there.
	mutable std::shared_ptr<const RenderScene> Gathered = nullptr;            // For that, where there was no Scene.

	// What a tool keeps as long as the editor runs, by its type.
	template <class T>
	T& Kept() const
	{
		std::any& kept = Memory[typeid(T)];
		if (!kept.has_value())
			kept = T();
		return std::any_cast<T&>(kept);
	}
};

// What the handles in the viewport hold while a tool is in use, instead of what is selected. They change the place, and
// the tool sees that it is another one.
struct ToolHandle
{
	Placement Place;
	bool Turns = true;   // Else it can only be moved.
	bool IsHeld = false; // The pointer drags it now.
	bool operator==(const ToolHandle& other) const
	{
		return Place.Position == other.Place.Position && Place.Rotation == other.Place.Rotation;
	}
};

// What is seen of a tool in the scene, besides the scene itself.
struct ToolPreview
{
	struct Body
	{
		EditableMesh Mesh;
		MeshRenderer Look;
		mat4 Place{1.0f};
	};
	std::vector<Body> Bodies;
	std::vector<RenderFace> Faces;
	std::vector<RenderLine> Lines;
	EntityId Hidden; // Whose place one of the bodies takes.
};

// What comes of a tool when it is accepted, all in one step.
struct ToolOutcome
{
	struct Thing // With a mesh, or with lines.
	{
		EntityId Entity; // That is changed. None: a new one.
		std::string Name;
		Placement Place; // Its scale does not count.
		Shared<EditMesh> Mesh;
		std::vector<AssetId> Materials;
		std::vector<Spline> Lines;
	};
	std::string Label; // Of the step: "Make box".
	std::vector<Thing> Things;
	std::vector<EntityId> Gone; // These are deleted.
};

// One of the tools while it is in use.
class ModelTool
{
public:
	virtual ~ModelTool() = default;

	// In every picture, before it is drawn. Not while the game is played.
	virtual void Use(ModelWork& work) = 0;
	virtual void DrawOver(ModelWork&, ImDrawList*) {} // Points, numbers and words over the picture.
	virtual void DrawSettings(ModelWork& work, SettingRows& rows) = 0;
	// Whether a key was the tool's. Not asked while something is typed or one flies. An Enter it leaves is Accept.
	virtual bool UseKeys(ModelWork&) { return false; }
	// Takes back what is under way. False: nothing is, so the tool ends.
	virtual bool Escape(ModelWork&) { return false; }

	// Its own steps, before it is accepted.
	virtual size_t Steps() const = 0; // That can be taken back.
	virtual bool CanUndo() const = 0;
	virtual bool CanRedo() const = 0;
	virtual bool Undo(ModelWork& work) = 0;
	virtual bool Redo(ModelWork& work) = 0;

	virtual bool IsReady() const = 0; // There is something to accept.
	virtual ToolOutcome Finish(ModelWork& work) = 0;
	// True, once: what it has is accepted, and it goes on with the next one.
	virtual bool WantsNext() { return false; }
	virtual void BeginNext(ModelWork&) {}
	virtual bool IsWorthKeeping() const { return false; } // Cancelled now, it comes back as it is with Ctrl+Z.
	// What it works on in the scene was changed. True: it goes on with that as it is now.
	virtual bool Follow(ModelWork&) { return false; }
	virtual const char* Help() const = 0;              // What the mouse and the keys do now, for the status bar.
	virtual uint8_t Parts() const { return AllParts; } // See NewShapePart.
	virtual ToolHandle* Handle() { return nullptr; }

	const ToolPreview& Preview() const { return m_Preview; }

protected:
	ToolPreview m_Preview;
};

// A tool whose steps are copies of all that counts of it. A State has a `ShapeLook Look` and can be compared.
template <class State>
class SteppedTool : public ModelTool
{
public:
	void Use(ModelWork& work) final
	{
		if (!std::exchange(m_HasBegun, true))
		{
			m_Now.Look = ShapeLook::Of(work.Made);
			m_Last = m_Now;
		}
		m_Now.Look = ShapeLook::Of(work.Made);
		const bool isAtRest = Work(work);
		if (isAtRest && !ImGui::IsAnyItemActive())
			Record();
		m_Preview = {};
		Show(work, m_Preview);
	}
	size_t Steps() const override { return m_Done.size(); }
	bool CanUndo() const override { return !m_Done.empty() || !(m_Now == m_Last); }
	bool CanRedo() const override { return !m_Undone.empty(); }
	bool Undo(ModelWork& work) override { return TakeBack(work) || Go(work, m_Done, m_Undone); }
	bool Redo(ModelWork& work) override { return Go(work, m_Undone, m_Done); }
	void BeginNext(ModelWork&) override
	{
		m_Last = m_Now;
		m_Done.clear();
		m_Undone.clear();
	}

protected:
	// All that a picture brings. False: something is under way, so that it is no step yet.
	virtual bool Work(ModelWork& work) = 0;
	virtual void Show(ModelWork& work, ToolPreview& preview) = 0;
	virtual void WhenTaken(ModelWork&) {} // m_Now is that of another step.

	void Settle() { m_Last = m_Now; } // What was changed since the last step is none of its own.
	void Record()                     // It is one, even in the middle of a drag.
	{
		if (m_Now == m_Last)
			return;
		m_Undone.clear();
		m_Done.push_back(std::exchange(m_Last, m_Now));
	}
	const State& Last() const { return m_Last; }
	template <class Change>
	void EachState(const Change& change) // That it can go back or on to, and the one it is in.
	{
		change(m_Now);
		change(m_Last);
		for (std::vector<State>* steps : {&m_Done, &m_Undone})
			for (State& state : *steps)
				change(state);
	}
	bool TakeBack(ModelWork& work) // What is no step yet.
	{
		m_Now.Look = m_Last.Look = ShapeLook::Of(work.Made);
		if (m_Now == m_Last)
			return false;
		m_Now = m_Last;
		WhenTaken(work);
		return true;
	}

	State m_Now;

private:
	bool Go(ModelWork& work, std::vector<State>& from, std::vector<State>& to)
	{
		if (from.empty())
			return false;
		to.push_back(std::move(m_Last));
		m_Now = m_Last = std::move(from.back());
		from.pop_back();
		m_Now.Look.To(work.Made);
		WhenTaken(work);
		return true;
	}

	State m_Last; // As it was at the last step.
	std::vector<State> m_Done, m_Undone;
	bool m_HasBegun = false;
};

// To a hundredth of a millimetre, so that the ground is at 0 and not a hair below it.
double Clean(double metres);
dvec3 Clean(const dvec3& place);
double Snapped(double value, double step); // With 0 it stays.
std::string MetresText(double metres);
// A reading beside the pointer, or somewhere else.
void DrawReading(const ModelWork& work, ImDrawList* list, std::string_view text);
void DrawReadingAt(const ModelWork& work, ImDrawList* list, ImVec2 at, std::string_view text);
// What one should know about what is made, over the tool's own buttons.
void DrawRemark(const ModelWork& work, ImDrawList* list, std::string_view text);

std::unique_ptr<ModelTool> MakeFormTool(Modelling::Form form, ModelWork& work);
EntityId FindCubeGridThing(const Workspace& workspace); // The mesh that it goes on with: a closed one that is selected.
std::unique_ptr<ModelTool> MakeCubeGridTool(ModelWork& work);
// From ExtrudePolygon on.
std::unique_ptr<ModelTool> MakeDrawTool(ToolId tool, ModelWork& work);

} // namespace Engine::Editor::Ui
