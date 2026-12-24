#include "Editor/View/ViewCamera.h"

#include <algorithm>
#include <cmath>

namespace Engine::Editor
{

constexpr float NearestCenter = 0.2f, FarthestCenter = 100000;

static float HalfHeight(const ViewCamera& camera) // Of what is seen at the center's distance.
{
	return camera.Distance * std::tan(glm::radians(camera.FieldOfView) * 0.5f);
}

RenderCamera ViewCamera::Eye(const Bounds& scene) const
{
	RenderCamera eye;
	eye.Position = Position;
	eye.Rotation = Rotation();
	eye.Lens.FieldOfView = FieldOfView;
	// Near enough to look at a coin, far enough for a landscape: what matters is how far away one looks.
	eye.Lens.Near = std::clamp(Distance * 0.01f, 0.001f, 0.1f);
	if (IsOrthographic)
	{
		eye.Lens.Kind = Projection::Orthographic;
		eye.Lens.Height = HalfHeight(*this) * 2;
		const vec3 ahead = Ahead();
		if (!scene.IsEmpty())
		{
			const float nearest =
				glm::dot(scene.Center() - Position, ahead) - glm::dot(scene.HalfSize(), glm::abs(ahead));
			eye.Position += ahead * std::min(nearest - 1, 0.0f);
		}
	}
	return eye;
}

void ViewCamera::Look(vec2 degrees)
{
	Yaw = std::remainder(Yaw + degrees.x, 360.0f);
	Pitch = std::clamp(Pitch + degrees.y, -90.0f, 90.0f);
}

void ViewCamera::Orbit(vec2 degrees)
{
	TurnTo(Yaw + degrees.x, Pitch + degrees.y);
}

void ViewCamera::TurnTo(float yaw, float pitch)
{
	const vec3 center = Center();
	Yaw = std::remainder(yaw, 360.0f);
	Pitch = std::clamp(pitch, -90.0f, 90.0f);
	Position = center - Ahead() * Distance;
}

void ViewCamera::Slide(vec2 pixels, float height)
{
	const float metres = 2 * HalfHeight(*this) / std::max(height, 1.0f);
	Position += Rotation() * vec3(-pixels.x * metres, pixels.y * metres, 0);
}

void ViewCamera::Approach(float steps)
{
	const float wanted = Distance * std::pow(0.88f, steps);
	const float kept = std::clamp(wanted, NearestCenter, FarthestCenter);
	Position += Ahead() * (Distance - wanted);
	Distance = kept;
}

void ViewCamera::ApproachTo(vec3 place, float steps)
{
	const float left = std::pow(0.88f, steps);
	Position = place + (Position - place) * left;
	Distance = std::clamp(Distance * left, NearestCenter, FarthestCenter);
}

void ViewCamera::Fly(vec3 metres)
{
	Position += Rotation() * vec3(metres.x, 0, -metres.z) + vec3(0, metres.y, 0);
}

void ViewCamera::LookAt(vec3 from, vec3 at)
{
	const vec3 degrees = ToEulerDegrees(LookRotation(at - from));
	Position = from;
	Pitch = degrees.x;
	Yaw = degrees.y;
	Distance = std::clamp(glm::distance(from, at), NearestCenter, FarthestCenter);
}

void ViewCamera::Frame(const Bounds& bounds, float aspect)
{
	const bool isEmpty = bounds.IsEmpty();
	const float half = glm::radians(FieldOfView) * 0.5f;
	float wanted = 0;
	if (IsOrthographic && !isEmpty) // Just as large as it is seen from there, with a little room around it.
	{
		const vec3 size = bounds.HalfSize();
		const float right = glm::dot(glm::abs(Rotation() * vec3(1, 0, 0)), size);
		const float up = glm::dot(glm::abs(Rotation() * vec3(0, 1, 0)), size);
		wanted = std::max({up, right / aspect, 0.05f}) * 1.1f / std::tan(half);
	}
	else
	{
		const float radius = isEmpty ? 5.0f : std::max(glm::length(bounds.HalfSize()), 0.05f);
		wanted = radius / std::sin(std::atan(std::tan(half) * std::min(aspect, 1.0f)));
	}
	Distance = std::clamp(wanted, NearestCenter, FarthestCenter);
	Position = (isEmpty ? vec3(0) : bounds.Center()) - Ahead() * Distance;
}

Ray RayThrough(const RenderCamera& eye, float aspect, vec2 place)
{
	const vec2 side((place.x * 2 - 1) * aspect, 1 - place.y * 2);
	if (eye.Lens.Kind == Projection::Orthographic)
		return {eye.Position + eye.Rotation * vec3(side * eye.Lens.Height * 0.5f, 0), eye.Rotation * vec3(0, 0, -1)};
	const float up = std::tan(glm::radians(eye.Lens.FieldOfView) * 0.5f);
	return {eye.Position, eye.Rotation * glm::normalize(vec3(side * up, -1))};
}

float ViewPicture::DepthOf(vec3 place) const
{
	return glm::dot(place - Eye.Position, Eye.Rotation * vec3(0, 0, -1));
}

float ViewPicture::MetresPerPoint(vec3 place) const
{
	const float height = Eye.Lens.Kind == Projection::Orthographic
							 ? Eye.Lens.Height
							 : 2 * DepthOf(place) * std::tan(glm::radians(Eye.Lens.FieldOfView) * 0.5f);
	return height / Size.y;
}

std::optional<vec2> ViewPicture::PointOf(vec3 place) const
{
	const float depth = DepthOf(place);
	if (Eye.Lens.Kind == Projection::Perspective && depth < 0.001f)
		return {};
	const vec3 seen = glm::conjugate(Eye.Rotation) * (place - Eye.Position);
	return Size * 0.5f + vec2(seen.x, -seen.y) / MetresPerPoint(place);
}

vec3 ViewPicture::ToEye(vec3 place) const
{
	const vec3 way = Eye.Position - place;
	const float length = glm::length(way);
	return Eye.Lens.Kind == Projection::Orthographic || length == 0 ? Eye.Rotation * vec3(0, 0, 1) : way / length;
}

} // namespace Engine::Editor
