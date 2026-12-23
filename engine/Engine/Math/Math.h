#pragma once
// The project's math types, and the conventions all code keeps to:
//   - right-handed, +Y up, metres; a camera and a light look along -Z (as in glTF)
//   - matrices are column-major and act on column vectors: world = parent * local
//   - depth is reversed: 1 at the near plane, 0 infinitely far away, in a floating-point buffer
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/ext/quaternion_float.hpp>
#include <glm/ext/quaternion_trigonometric.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace Engine
{

using glm::mat3;
using glm::mat4;
using glm::quat;
using glm::uvec2;
using glm::vec2;
using glm::vec3;
using glm::vec4;

// To clip space with reversed depth and no far plane. verticalFov: radians.
mat4 PerspectiveReversed(float verticalFov, float aspect, float nearPlane);

// Degrees around X (pitch), Y (yaw) and Z (roll), turning around Z first, then X, then Y: how people think of a camera.
quat FromEulerDegrees(vec3 degrees);
// One of the many ways to write it: pitch from -90 to 90, the others from -180 to 180. Looking straight up or down
// roll is 0.
vec3 ToEulerDegrees(quat rotation);
// That one of all ways to write it that is nearest to `near`: what turns steadily has numbers that change steadily.
vec3 ToEulerDegrees(quat rotation, vec3 near);
// The shortest way round from one to the other, 0 to 1.
quat MixRotations(quat from, quat to, float share);
// For a camera or a light that looks along a direction, of any length, with its upper side up. Looking straight down
// -Z is up, looking straight up +Z.
quat LookRotation(vec3 direction);

struct Placement
{
	vec3 Position{0.0f};
	quat Rotation{1.0f, 0.0f, 0.0f, 0.0f};
	vec3 Scale{1.0f};
};
mat4 ToMatrix(const Placement& placement); // Scales first, then turns, then moves.
// a * b, for matrices that only place things: their last row is 0, 0, 0, 1.
inline mat4 MultiplyPlaces(const mat4& a, const mat4& b)
{
	mat4 out(0.0f);
	for (int column = 0; column < 4; column++)
		for (int row = 0; row < 3; row++)
			out[column][row] = a[0][row] * b[column][0] + a[1][row] * b[column][1] + a[2][row] * b[column][2] +
							   (column == 3 ? a[3][row] : 0.0f);
	out[3][3] = 1;
	return out;
}
// Shear is lost: a turned thing in a parent that is stretched one way has no exact placement of its own. A mirrored
// matrix gets a negative scale along X.
Placement FromMatrix(const mat4& matrix);

} // namespace Engine
