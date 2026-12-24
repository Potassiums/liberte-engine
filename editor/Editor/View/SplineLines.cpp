#include "Editor/View/SplineLines.h"

#include "Editor/Modelling/MeshTools.h"
#include "Engine/Modelling/ModellingComponents.h"
#include "Engine/World/Transform.h"
#include "Engine/World/World.h"

#include <algorithm>

namespace Engine::Editor
{

namespace
{

constexpr double Within = 0.01; // Metres that a curve may be cut short by.

// Each piece of each line, in the world.
void EachPiece(const World& world, Entity entity, const std::function<void(vec3, vec3)>& use)
{
	const Splines* splines = world.TryGet<Splines>(entity);
	if (!splines || splines->Lines.empty())
		return;
	const dmat4 place(WorldMatrix(world, entity));
	for (const Spline& line : splines->Lines)
	{
		std::vector<vec3> points;
		for (const dvec3& point : Modelling::LineOf(line, Within))
			points.emplace_back(place * dvec4(point, 1));
		for (size_t i = 0; i + (line.IsClosed ? 0 : 1) < points.size(); i++)
			use(points[i], points[(i + 1) % points.size()]);
	}
}

} // namespace

void AppendSplineLines(const World& world, Entity entity, vec4 color, float width, std::vector<RenderLine>& lines)
{
	EachPiece(world, entity, [&](vec3 from, vec3 to) { lines.push_back({from, to, color, width}); });
}

Bounds BoundsOfSplines(const World& world, Entity entity)
{
	Bounds bounds;
	EachPiece(world, entity,
		[&](vec3 from, vec3 to)
		{
			bounds.Add(from);
			bounds.Add(to);
		});
	return bounds;
}

std::optional<SplineHit> FindSpline(
	const World& world, const ViewPicture& picture, vec2 pointer, float within, const std::function<bool(Entity)>& isIn)
{
	std::optional<SplineHit> best;
	for (const World::OutlineEntry& entry : world.Outline())
	{
		if (!world.Has<Splines>(entry.At) || (isIn && !isIn(entry.At)))
			continue;
		EachPiece(world, entry.At,
			[&](vec3 from, vec3 to)
			{
				const std::optional<vec2> a = picture.PointOf(from), b = picture.PointOf(to);
				if (!a || !b)
					return;
				const vec2 along = *b - *a;
				const float length = glm::dot(along, along);
				const float share = length > 0 ? std::clamp(glm::dot(pointer - *a, along) / length, 0.0f, 1.0f) : 0;
				const float away = glm::length(*a + along * share - pointer);
				if (away > within)
					return;
				within = away;
				best = SplineHit{entry.At, glm::length(glm::mix(from, to, share) - picture.RayAt(pointer).From)};
			});
	}
	return best;
}

} // namespace Engine::Editor
