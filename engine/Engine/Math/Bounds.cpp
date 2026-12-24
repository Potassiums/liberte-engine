#include "Engine/Math/Bounds.h"

namespace Engine
{

Bounds Transformed(const Bounds& bounds, const mat4& matrix)
{
	if (bounds.IsEmpty())
		return bounds;
	const vec3 center = vec3(matrix * vec4(bounds.Center(), 1));
	const vec3 half = bounds.HalfSize();
	const vec3 reach =
		glm::abs(vec3(matrix[0])) * half.x + glm::abs(vec3(matrix[1])) * half.y + glm::abs(vec3(matrix[2])) * half.z;
	return {center - reach, center + reach};
}

void Frustum::Add(vec4 plane)
{
	const float length = glm::length(vec3(plane));
	if (length > 1e-12f)
		Planes[Count++] = plane / length;
}

bool Frustum::Touches(const Bounds& bounds) const
{
	if (bounds.IsEmpty())
		return false;
	const vec3 center = bounds.Center(), half = bounds.HalfSize();
	for (int i = 0; i < Count; i++)
	{
		const vec3 normal(Planes[i]);
		if (glm::dot(normal, center) + Planes[i].w + glm::dot(glm::abs(normal), half) < 0)
			return false;
	}
	return true;
}

Frustum SidesOf(const mat4& clipFromWorld)
{
	const mat4 rows = glm::transpose(clipFromWorld);
	Frustum frustum;
	frustum.Add(rows[3] + rows[0]);
	frustum.Add(rows[3] - rows[0]);
	frustum.Add(rows[3] + rows[1]);
	frustum.Add(rows[3] - rows[1]);
	return frustum;
}

Frustum FrustumOf(const mat4& clipFromWorld)
{
	const mat4 rows = glm::transpose(clipFromWorld);
	Frustum frustum = SidesOf(clipFromWorld);
	frustum.Add(rows[2]);
	frustum.Add(rows[3] - rows[2]);
	return frustum;
}

} // namespace Engine
