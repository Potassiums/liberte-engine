#pragma once
// Where the editor looks at the scene from, and how that is moved: by the mouse in the window, by the navigation gizmo,
// by commands. It belongs to no scene and is no step of the history.
#include "Engine/Math/Bounds.h"
#include "Engine/Math/TriangleTree.h"
#include "Engine/Render/RenderScene.h"

namespace Engine::Editor
{

struct ViewCamera
{
	vec3 Position{0.0f};
	float Yaw = 0;      // Degrees: 0 along -Z, positive to the left.
	float Pitch = 0;    // From straight down, -90, to straight up.
	float Distance = 1; // Ahead lies what it is turned around, in metres.
	float FieldOfView = 60;
	bool IsOrthographic = false; // As large as it is seen at that distance.

	ViewCamera() { LookAt({6, 5, 9}, {0, 0, 0}); }
	quat Rotation() const { return FromEulerDegrees({Pitch, Yaw, 0}); }
	vec3 Ahead() const { return Rotation() * vec3(0, 0, -1); }
	vec3 Center() const { return Position + Ahead() * Distance; }
	// What the renderer takes. `scene`: the box around everything, which one without a perspective stands before.
	RenderCamera Eye(const Bounds& scene) const;

	void Look(vec2 degrees);             // Turns where it stands: to the left and up.
	void Orbit(vec2 degrees);            // The same around the center.
	void TurnTo(float yaw, float pitch); // Around the center.
	// Along the picture, so that what is at the center's distance stays under the pointer. `pixels`: to the right and
	// down, as a pointer moves; `height`: of the picture.
	void Slide(vec2 pixels, float height);
	// Nearer to the center for positive steps, each a tenth of the way or so. Close by it pushes the center ahead.
	void Approach(float steps);
	void ApproachTo(vec3 place, float steps); // The same to any place, which stays where it is in the picture.
	void Fly(vec3 metres);                    // To its right, up and ahead.
	void LookAt(vec3 from, vec3 at);
	// So that all of the box is in the picture, from the side it looks from now. `aspect`: width by height.
	void Frame(const Bounds& bounds, float aspect);
};

// Through a place of the picture, from (0, 0) in the upper left corner to (1, 1). Its direction has a length of 1.
Ray RayThrough(const RenderCamera& eye, float aspect, vec2 place);

// The picture of the scene as it lies on the screen: places in it are points to the right and down from its upper left
// corner.
struct ViewPicture
{
	RenderCamera Eye;
	vec2 Size{1.0f};

	Ray RayAt(vec2 point) const { return RayThrough(Eye, Size.x / Size.y, point / Size); }
	std::optional<vec2> PointOf(vec3 place) const; // None: it is beside or behind the eye.
	float DepthOf(vec3 place) const;               // How far ahead it is.
	float MetresPerPoint(vec3 place) const;        // How large what is one point large there is.
	vec3 ToEye(vec3 place) const;                  // The direction.
};

} // namespace Engine::Editor
