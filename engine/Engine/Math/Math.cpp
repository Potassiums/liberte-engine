#include "Engine/Math/Math.h"

#include <cmath>

namespace Engine
{

mat4 PerspectiveReversed(float verticalFov, float aspect, float nearPlane)
{
	const float scale = 1.0f / std::tan(verticalFov * 0.5f);
	mat4 projection(0.0f);
	projection[0][0] = scale / aspect;
	projection[1][1] = scale;
	projection[2][3] = -1.0f;
	projection[3][2] = nearPlane;
	return projection;
}

} // namespace Engine
