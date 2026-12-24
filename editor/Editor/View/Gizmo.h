#pragma once
// The handles by which what is selected is moved, turned and scaled: where they stand, which of them is under the
// pointer, and what pulling one does. How they look is not decided here, and nothing is changed here either.
#include "Editor/View/ViewCamera.h"
#include "Engine/Core/Id.h"

#include <array>
#include <span>

namespace Engine::Editor
{

enum class GizmoTool : uint8_t
{
	Select,
	Move,
	Rotate,
	Scale,
};
void Describe(EnumBuilder<GizmoTool>& type);

enum class GizmoAxes : uint8_t // Which way they point.
{
	Global,
	Local,  // As the main one of what is selected; the others are changed along their own.
	Parent, // As the main one's parent.
	Gimbal, // Those that its three angles turn it around.
	View,
	Cursor,
};
void Describe(EnumBuilder<GizmoAxes>& type);

enum class GizmoPivot : uint8_t // What several are turned and scaled around, and where the handles stand.
{
	Median, // In the middle of where they are.
	Bounds, // In the middle of the box around them.
	Main,
	Each, // Every one around itself.
	Cursor,
};
void Describe(EnumBuilder<GizmoPivot>& type);

enum class GizmoPart : uint8_t
{
	None,
	X,
	Y,
	Z,
	YZ, // The squares between two arrows.
	XZ,
	XY,
	All,
};

struct GizmoSnapping
{
	bool MovesInSteps = false; // Holding Ctrl turns each of the three around.
	bool RotatesInSteps = false;
	bool ScalesInSteps = false;
	bool CountsFromZero = false; // From the world's zero, not from where it stood.
	float MoveStep = 0.5f;
	float RotateStep = 5;
	float ScaleStep = 0.1f;
};
void Describe(StructBuilder<GizmoSnapping>& type);

struct GizmoThing // One of what is selected.
{
	EntityId Id;
	Placement Place; // In the world.
	quat ParentRotation{1.0f, 0.0f, 0.0f, 0.0f};
};

struct GizmoPlace
{
	vec3 At{0.0f};
	std::array<vec3, 3> Axes{vec3(1, 0, 0), vec3(0, 1, 0), vec3(0, 0, 1)}; // Of length 1; Gimbal's need not be square.
	GizmoAxes Kind = GizmoAxes::Global;
	GizmoPivot Pivot = GizmoPivot::Median;
};
// `things`: at least one, the main one last. `bounds`: around all of them; may be empty.
GizmoPlace PlaceGizmo(std::span<const GizmoThing> things, const Bounds& bounds, GizmoTool tool, GizmoAxes axes,
	GizmoPivot pivot, const Placement& cursor, const quat& view);

// How it stands in a picture. It is always as large on the screen.
struct GizmoStand
{
	// In shares of its length.
	static constexpr float ArrowFrom = 0.13f, SquareFrom = 0.24f, SquareTo = 0.44f, Ring = 0.9f, CubeAt = 0.92f;

	GizmoTool Tool = GizmoTool::Move;
	GizmoPlace Place;
	float Size = 0;   // Its length in metres,
	float Length = 0; // and in points.
	// How well each part can be seen and pulled, from 0 to 1: an arrow that points at the eye cannot.
	std::array<float, 8> Shown{};

	// None: there is nothing to pull, or it is at the eye or behind it.
	static std::optional<GizmoStand> Of(
		GizmoTool tool, const GizmoPlace& place, const ViewPicture& picture, float length);
	// `scale`: how many points of the screen one of the design is.
	GizmoPart PartAt(const ViewPicture& picture, vec2 pointer, float scale) const;

	vec3 NormalOf(int lacking) const; // Of the square between the two other axes.
	std::array<vec3, 4> Square(int lacking) const;
	vec3 RingAt(int axis, float angle) const; // The direction from the middle. A positive angle is a positive turn.
	bool IsRingSeen(int axis, float angle, const ViewPicture& picture) const; // Its far half is not.
};

// What pulling does to one thing after the other.
struct GizmoChange
{
	vec3 Move{0.0f};  // Metres along the three axes.
	float Turn = 0;   // Degrees around the axis `Axis`.
	int Axis = 0;     //
	vec3 Scale{1.0f}; // Times, along the three axes.
};
Placement Apply(const GizmoChange& change, const GizmoPlace& gizmo, const Placement& place);

class GizmoDrag
{
public:
	// None: the pointer means nothing there.
	static std::optional<GizmoDrag> Begin(const GizmoStand& stand, GizmoPart part, const ViewPicture& picture,
		vec2 pointer, std::vector<GizmoThing> things);

	struct Hand
	{
		vec2 Pointer{0.0f};
		bool TurnsSnapping = false; // Ctrl.
		bool IsFine = false;        // Shift: steps of a tenth, or of a fifth when turning.
	};
	// False: the pointer means nothing there, so everything stays where it was pulled to before.
	bool Pull(const ViewPicture& picture, const Hand& hand, const GizmoSnapping& snapping);

	GizmoPart Part() const { return m_Part; }
	const GizmoStand& Began() const { return m_Stand; }
	const GizmoChange& Change() const { return m_Change; }
	float GrabbedAngle() const { return m_GrabbedAngle; } // Where on the ring; see GizmoStand::RingAt.
	GizmoPlace Place() const;                             // Where the handles are now.
	// Where the things are now.
	std::vector<GizmoThing> Things() const;

private:
	bool PullMove(const ViewPicture& picture, const Hand& hand, const GizmoSnapping& snapping);
	bool PullTurn(const ViewPicture& picture, const Hand& hand, const GizmoSnapping& snapping);
	bool PullScale(const ViewPicture& picture, const Hand& hand, const GizmoSnapping& snapping);

	GizmoStand m_Stand; // As it was taken.
	GizmoPart m_Part = GizmoPart::None;
	std::vector<GizmoThing> m_Things; // As they were.
	vec2 m_Pointer{0.0f};
	vec3 m_Normal{0.0f};  // Of the plane it is pulled in.
	vec3 m_Grabbed{0.0f}; // Where on it, or in x how far along the axis.
	float m_GrabbedAngle = 0;
	float m_Angle = 0;  // Of the pointer on the ring at last.
	float m_Turned = 0; // Radians since the beginning, on and on past a whole turn.
	vec2 m_Along{0.0f}; // The way on the screen that turns, for a ring that is seen from its edge.
	float m_Reach = 0;  // How many points of it are one radian. 0: the angle counts.
	GizmoChange m_Change;
};

} // namespace Engine::Editor
