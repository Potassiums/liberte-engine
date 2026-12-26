#include "Editor/View/HelperLines.h"

#include "Editor/View/SunHandle.h"
#include "Engine/Audio/AudioComponents.h"
#include "Engine/World/World.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace Engine::Editor
{

namespace
{

constexpr vec4 LampColor(1.0f, 0.86f, 0.45f, 0.75f), CameraColor(0.8f, 0.83f, 0.88f, 0.8f),
	SoundColor(0.45f, 0.82f, 0.92f, 0.75f);

struct Pen
{
	std::vector<RenderLine>& Lines;
	Placement Place; // Without its scale: neither a lamp nor a camera is stretched by it.
	vec4 Color;

	vec3 At(vec3 local) const { return Place.Position + Place.Rotation * local; }
	void Add(vec3 from, vec3 to) const { Lines.push_back({At(from), At(to), Color}); }
	// Around an axis of the entity.
	void AddCircle(vec3 center, vec3 x, vec3 y, float radius) const
	{
		constexpr int Parts = 48;
		const auto point = [&](int i)
		{
			const float angle = float(i) * 2 * std::numbers::pi_v<float> / Parts;
			return center + (x * std::cos(angle) + y * std::sin(angle)) * radius;
		};
		for (int i = 0; i < Parts; i++)
			Add(point(i), point(i + 1));
	}
};

void AddFrustum(const Pen& pen, const Camera& lens, float aspect)
{
	const bool isFlat = lens.Kind == Projection::Orthographic;
	// Not to the end of the world: far enough to see which way it looks and how wide.
	const float from = lens.Near,
				to = isFlat ? std::max(lens.Near * 2, lens.Height * 1.5f) : std::max(lens.Near * 4, 3.0f);
	const float slope = std::tan(glm::radians(lens.FieldOfView) * 0.5f);
	const auto corners = [&](float distance)
	{
		const float up = isFlat ? lens.Height * 0.5f : distance * slope;
		const float right = up * aspect;
		return std::array{vec3(-right, -up, -distance), vec3(right, -up, -distance), vec3(right, up, -distance),
			vec3(-right, up, -distance)};
	};
	const std::array<vec3, 4> first = corners(from), last = corners(to);
	for (size_t i = 0; i < 4; i++)
	{
		pen.Add(first[i], first[(i + 1) % 4]);
		pen.Add(last[i], last[(i + 1) % 4]);
		pen.Add(first[i], last[i]);
	}
	// Which side is up.
	const float width = last[2].x * 0.35f, top = last[2].y * 1.08f;
	const std::array tip{vec3(-width, top, -to), vec3(width, top, -to), vec3(0, top + width, -to)};
	for (size_t i = 0; i < 3; i++)
		pen.Add(tip[i], tip[(i + 1) % 3]);
}

void AddCone(const Pen& pen, const SpotLight& lamp)
{
	const float angle = glm::radians(lamp.OuterAngle);
	const float radius = lamp.Range * std::sin(angle), ahead = lamp.Range * std::cos(angle);
	const vec3 x(1, 0, 0), y(0, 1, 0);
	pen.AddCircle(vec3(0, 0, -ahead), x, y, radius);
	const float inner = glm::radians(std::min(lamp.InnerAngle, lamp.OuterAngle));
	pen.AddCircle(vec3(0, 0, -lamp.Range * std::cos(inner)), x, y, lamp.Range * std::sin(inner));
	for (const vec3 way : {x, -x, y, -y})
		pen.Add(vec3(0), way * radius + vec3(0, 0, -ahead));
}

} // namespace

void AppendHelperLines(
	const World& world, Entity entity, AnimationPlayer& animations, float aspect, std::vector<RenderLine>& lines)
{
	const Camera* camera = world.TryGet<Camera>(entity);
	const DirectionalLight* sun = world.TryGet<DirectionalLight>(entity);
	const PointLight* point = world.TryGet<PointLight>(entity);
	const SpotLight* spot = world.TryGet<SpotLight>(entity);
	const SoundSource* sound = world.TryGet<SoundSource>(entity);
	if (sound && !sound->IsInSpace)
		sound = nullptr;
	const bool isSun = sun || world.Has<Atmosphere>(entity);
	if (!camera && !isSun && !point && !spot && !sound)
		return;
	Pen pen{lines, PlaceInView(world, entity, animations), LampColor};
	const vec3 x(1, 0, 0), y(0, 1, 0), z(0, 0, 1);
	if (point)
	{
		pen.AddCircle(vec3(0), x, y, point->Range);
		pen.AddCircle(vec3(0), y, z, point->Range);
		pen.AddCircle(vec3(0), z, x, point->Range);
	}
	if (spot)
		AddCone(pen, *spot);
	if (sound)
	{
		pen.Color = SoundColor;
		for (const float reach : {sound->Near, sound->Far}) // As loud as it is up to the first, silent from the second.
		{
			pen.AddCircle(vec3(0), x, y, reach);
			pen.AddCircle(vec3(0), y, z, reach);
			pen.AddCircle(vec3(0), z, x, reach);
		}
		pen.Color = LampColor;
	}
	if (isSun)
	{
		pen.AddCircle(vec3(0), x, y, 0.35f);
		for (const vec3 from : {vec3(0), x * 0.35f, -x * 0.35f, y * 0.35f, -y * 0.35f})
			pen.Add(from, from - z * 2.0f);
	}
	if (camera)
	{
		pen.Color = CameraColor;
		AddFrustum(pen, *camera, aspect);
	}
}

} // namespace Engine::Editor
