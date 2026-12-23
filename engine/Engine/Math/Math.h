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

} // namespace Engine
