#include "Editor/View/ColliderLines.h"

#include "Engine/Math/Outline.h"
#include "Engine/Physics/JointShape.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Physics/SolidShape.h"
#include "Engine/Physics/SolidTiles.h"
#include "Engine/World/World.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace Engine::Editor
{

namespace
{

constexpr int s_HalfCircle = 16; // Lines to make one of.
constexpr float s_HalfTurn = 3.14159265f;
constexpr size_t s_MostMeshLines = 100'000; // Of all meshes together.

class LineMaker
{
public:
	LineMaker(std::vector<RenderLine>& out, bool isFlat)
		: m_Out(out),
		  m_IsFlat(isFlat)
	{
	}
	void Begin(const mat4& place, const vec4& color)
	{
		m_Place = place;
		m_Color = color;
	}

	void Add(vec3 from, vec3 to)
	{
		m_Out.push_back({vec3(m_Place * vec4(from, 1)), vec3(m_Place * vec4(to, 1)), m_Color});
	}
	void AddLoop(std::span<const vec3> points)
	{
		for (size_t i = 0; i < points.size(); i++)
			Add(points[i], points[(i + 1) % points.size()]);
	}
	// An outline in the plane of X and Y, and how far it reaches out of that on both sides.
	void AddPrism(std::span<const vec2> outline, float depth)
	{
		if (m_IsFlat)
		{
			AddShadow(outline, depth);
			return;
		}
		for (const float z : {-depth, depth})
		{
			m_Points.clear();
			for (const vec2& point : outline)
				m_Points.emplace_back(point, z);
			AddLoop(m_Points);
		}
		for (const vec2& point : outline)
			Add({point, -depth}, {point, depth});
	}
	// What is turned out of the plane is as wide there as one sees it from the front.
	void AddShadow(std::span<const vec2> outline, float depth)
	{
		std::vector<vec2> points;
		for (const float z : {-depth, depth})
			for (const vec2& point : outline)
				points.emplace_back(m_Place * vec4(point, z, 1));
		points = OutlineAround(std::move(points), points.size());
		for (size_t i = 0; i < points.size(); i++)
			m_Out.push_back(
				{vec3(points[i], m_Place[3].z), vec3(points[(i + 1) % points.size()], m_Place[3].z), m_Color});
	}
	// Two half circles, pulled apart along Y.
	void AddRound(vec3 side, float radius, float straight)
	{
		m_Points.clear();
		for (const float half : {0.0f, 1.0f})
			for (int i = 0; i <= s_HalfCircle; i++)
			{
				const float angle = s_HalfTurn * (half + static_cast<float>(i) / s_HalfCircle);
				const float y = radius * std::sin(angle) + (half == 0 ? straight : -straight);
				m_Points.push_back(side * (radius * std::cos(angle)) + vec3(0, y, 0));
			}
		AddLoop(m_Points);
	}
	void AddRing(float radius, float y)
	{
		m_Points.clear();
		for (int i = 0; i < 2 * s_HalfCircle; i++)
		{
			const float angle = s_HalfTurn * static_cast<float>(i) / s_HalfCircle;
			m_Points.emplace_back(radius * std::cos(angle), y, radius * std::sin(angle));
		}
		AddLoop(m_Points);
	}
	void AddArrow(vec2 from, float length)
	{
		const vec3 start(from, 0), tip = start + vec3(0, length, 0);
		Add(start, tip);
		for (const float side : {-0.35f, 0.35f})
			Add(tip, tip + vec3(side, -0.35f, 0) * length);
	}

private:
	std::vector<RenderLine>& m_Out;
	bool m_IsFlat;
	mat4 m_Place{1.0f};
	vec4 m_Color{1.0f};
	std::vector<vec3> m_Points;
};

std::array<vec2, 4> CornersOf(vec2 from, vec2 to)
{
	return {from, vec2(to.x, from.y), to, vec2(from.x, to.y)};
}

float ArrowOn(float width)
{
	return std::min(0.5f, width * 0.4f);
}

void AddTiles(LineMaker& lines, const Collider& collider, const TileMap& map, SceneShapes& shapes, bool isFlat)
{
	const SheetShape& sheet = shapes.SheetOf(map.Texture);
	const vec2 cell = CellSizeOf(map, ShownShape(sheet.Frames, 0));
	const SolidTiles solids(sheet.Sheet, sheet.Picture);
	std::vector<SolidPiece> pieces;
	for (const TileChunk& chunk : map.Chunks)
		solids.PiecesOf(chunk, pieces);
	std::vector<vec2> outline;
	for (const SolidPiece& piece : pieces)
	{
		outline.clear();
		if (piece.Points.empty())
			std::ranges::copy(CornersOf(piece.From * cell, piece.To * cell), std::back_inserter(outline));
		for (const vec2& point : piece.Points)
			outline.push_back(point * cell);
		lines.AddPrism(outline, isFlat ? 0 : collider.Size.z / 2);
		if (collider.IsOneWay)
			lines.AddArrow(vec2((piece.From.x + piece.To.x) / 2, piece.To.y) * cell,
				ArrowOn((piece.To.x - piece.From.x) * cell.x));
	}
}

void AddSolid(LineMaker& lines, const Collider& collider, const SolidShape& solid, bool isFlat)
{
	float top = solid.Half.y, width = solid.Half.x * 2;
	switch (solid.Shape)
	{
	case ColliderShape::Box:
		lines.AddPrism(CornersOf(-vec2(solid.Half), vec2(solid.Half)), solid.Half.z);
		break;
	case ColliderShape::Polygon:
		lines.AddPrism(solid.Points, solid.Half.z);
		top = std::ranges::max(solid.Points, {}, &vec2::y).y;
		break;
	case ColliderShape::Sphere:
	case ColliderShape::Capsule:
		top = solid.Straight + solid.Radius;
		width = solid.Radius * 2;
		lines.AddRound(vec3(1, 0, 0), solid.Radius, solid.Straight);
		if (isFlat)
		{
			lines.Add(vec3(0), vec3(solid.Radius, 0, 0)); // One sees it roll.
			break;
		}
		lines.AddRound(vec3(0, 0, 1), solid.Radius, solid.Straight);
		lines.AddRing(solid.Radius, solid.Straight);
		if (solid.Straight > 0)
			lines.AddRing(solid.Radius, -solid.Straight);
		break;
	case ColliderShape::Convex: // These come from their meshes.
	case ColliderShape::Mesh:
	case ColliderShape::Tiles:
		break;
	}
	if (collider.IsOneWay)
		lines.AddArrow({0, top}, ArrowOn(width));
}

struct MeshLines
{
	std::shared_ptr<const SolidMesh> Solid;
	mat4 Place{1.0f};
	vec4 Color{1.0f};
};

// A level has more triangles than anybody can look at. Then of each mesh only its first lines are drawn, which are the
// ones that tell the most.
void AddMeshes(LineMaker& lines, const std::vector<MeshLines>& meshes)
{
	size_t all = 0;
	for (const MeshLines& mesh : meshes)
		all += mesh.Solid->Lines().size();
	const double share =
		std::min(1.0, static_cast<double>(s_MostMeshLines) / static_cast<double>(std::max<size_t>(all, 1)));
	for (const MeshLines& mesh : meshes)
	{
		lines.Begin(mesh.Place, mesh.Color);
		const std::vector<SolidMesh::Line>& edges = mesh.Solid->Lines();
		const auto count = static_cast<size_t>(std::ceil(static_cast<double>(edges.size()) * share));
		for (const auto& [from, to] : std::span(edges).first(count))
			lines.Add(mesh.Solid->Points[from], mesh.Solid->Points[to]);
	}
}

// The middle of the body that a joint holds, or of what is solid without one.
vec3 MiddleOf(const World& world, Entity entity, AnimationPlayer& animations)
{
	const Collider* collider = world.TryGet<Collider>(entity);
	const bool hasCenter = collider && !IsOfMeshes(collider->Shape) && collider->Shape != ColliderShape::Tiles;
	return vec3(WorldMatrix(world, entity, animations) * vec4(hasCenter ? collider->Center : vec3(0), 1));
}

void AddCross(LineMaker& lines, const vec3& at, float size, bool isFlat)
{
	for (int axis = 0; axis < (isFlat ? 2 : 3); axis++)
	{
		vec3 way(0);
		way[axis] = size;
		lines.Add(at - way, at + way);
	}
}

// Part of a circle, from one angle to another.
void AddArc(LineMaker& lines, const vec3& at, const vec3& axis, const vec3& from, float least, float most)
{
	const int count = std::max(static_cast<int>(std::ceil((most - least) / s_HalfTurn * s_HalfCircle)), 1);
	const auto point = [&](int i)
	{
		return at +
			   glm::angleAxis(least + (most - least) * static_cast<float>(i) / static_cast<float>(count), axis) * from;
	};
	for (int i = 0; i < count; i++)
		lines.Add(point(i), point(i + 1));
}

void AddJoint(
	LineMaker& lines, const World& world, Entity entity, const Joint& joint, AnimationPlayer& animations, bool isFlat)
{
	const mat4 place = WorldMatrix(world, entity, animations);
	const Result<JointEnds> ends = FindEnds(world, entity, joint);
	const mat4 hook = ends && ends->Hook != Entity::None ? WorldMatrix(world, ends->Hook, animations) : mat4(1);
	const Result<JointShape> measured = MeasureJoint(joint, place, hook, isFlat);
	if (!ends || !measured || joint.IsBroken)
	{
		lines.Begin(mat4(1), LooseColor);
		AddCross(lines, vec3(place * vec4(joint.Position, 1)), 0.15f, isFlat);
		return;
	}
	const JointShape& shape = *measured;
	const auto beside = [&](vec3 point) // As everything in a flat scene, it is seen where its entity is.
	{
		if (isFlat)
			point.z = shape.At.z;
		return point;
	};
	const vec3 at = shape.At, own = beside(MiddleOf(world, ends->Own, animations));
	const vec3 other = ends->Other == Entity::None ? shape.OtherAt : beside(MiddleOf(world, ends->Other, animations));
	const float size =
		std::clamp(std::max(glm::distance(at, own), glm::distance(shape.OtherAt, other)) * 0.9f, 0.12f, 1.0f);
	lines.Begin(mat4(1), JointColor * vec4(1, 1, 1, 0.5f));
	lines.Add(own, at);
	lines.Add(shape.OtherAt, other);
	lines.Begin(mat4(1), JointColor);
	AddCross(lines, at, size * 0.15f, isFlat);

	// Its limits belong to the other side, so they stay where they are while this one moves.
	const vec3& axis = shape.Axis;
	const vec3 toOwn = own - at, aside = toOwn - axis * glm::dot(toOwn, axis);
	const vec3 now = (glm::length(aside) > size * 0.05f ? glm::normalize(aside) : shape.Normal) * size;
	switch (shape.Kind)
	{
	case JointKind::Fixed:
		for (const float side : {-1.0f, 1.0f})
			AddArc(lines, at + (isFlat ? vec3(0) : axis * (side * size * 0.1f)), isFlat ? vec3(0, 0, 1) : axis,
				(isFlat ? vec3(1, 0, 0) : shape.Normal) * (size * (isFlat && side < 0 ? 0.15f : 0.25f)), 0,
				2 * s_HalfTurn);
		break;
	case JointKind::Hinge:
	{
		if (!isFlat)
			lines.Add(at - axis * size, at + axis * size);
		if (!shape.HasLimits)
		{
			AddArc(lines, at, axis, now * 0.4f, 0, 2 * s_HalfTurn);
			break;
		}
		const float travel = glm::radians(joint.Travel);
		AddArc(lines, at, axis, now, shape.Least - travel, shape.Most - travel);
		for (const float end : {shape.Least, shape.Most})
			lines.Add(at, at + glm::angleAxis(end - travel, axis) * now);
		break;
	}
	case JointKind::Slider:
	{
		const float travel = shape.HasLimits ? joint.Travel : 0;
		const vec3 across = shape.Normal * (size * 0.3f), over = glm::cross(axis, across);
		const float least = shape.HasLimits ? shape.Least : -size, most = shape.HasLimits ? shape.Most : size;
		lines.Add(at + axis * (least - travel), at + axis * (most - travel));
		for (const float end : {least, most})
		{
			const vec3 tip = at + axis * (end - travel);
			// Where it ends there is a bar, and where it goes on an arrow.
			const vec3 back = shape.HasLimits ? vec3(0) : axis * (end * -0.3f);
			for (const vec3& way : {across, over})
				if (!isFlat || std::abs(way.z) < size * 0.01f)
					for (const float side : {-1.0f, 1.0f})
						lines.Add(tip, tip + back + way * side);
		}
		break;
	}
	case JointKind::Ball:
	{
		// While a game is played its own axis has gone from the middle of the cone, which nobody keeps for this.
		if (!shape.HasLimits || joint.Travel != 0)
		{
			AddArc(lines, at, axis, shape.Normal * (size * 0.25f), 0, 2 * s_HalfTurn);
			if (!isFlat)
			{
				AddArc(lines, at, shape.Normal, axis * (size * 0.25f), 0, 2 * s_HalfTurn);
				AddArc(lines, at, glm::cross(axis, shape.Normal), axis * (size * 0.25f), 0, 2 * s_HalfTurn);
			}
			break;
		}
		const vec3 along = axis * (glm::dot(toOwn, axis) < 0 ? -size : size);
		const vec3 rim = glm::angleAxis(shape.Most, glm::cross(shape.Normal, axis)) * along;
		const vec3 middle = axis * glm::dot(rim, axis);
		AddArc(lines, at + middle, axis, rim - middle, 0, 2 * s_HalfTurn);
		for (int i = 0; i < 4; i++)
			lines.Add(at, at + glm::angleAxis(s_HalfTurn / 2 * static_cast<float>(i), axis) * rim);
		break;
	}
	case JointKind::Distance:
		lines.Add(at, shape.OtherAt);
		AddCross(lines, shape.OtherAt, size * 0.15f, isFlat);
		break;
	}
}

} // namespace

std::vector<RenderLine> LinesOfColliders(const World& world, SceneShapes& shapes, AnimationPlayer& animations)
{
	std::vector<RenderLine> out;
	const bool isFlat = FindRules(world).Rules.IsFlat;
	LineMaker lines(out, isFlat);
	const MeshFinder finder(world);
	std::vector<MeshSource> sources;
	std::vector<MeshLines> meshes;
	world.Each<Collider>(
		[&](Entity entity, const Collider& collider)
		{
			const mat4 place = WorldMatrix(world, entity, animations);
			const vec4& color = collider.IsTrigger ? TriggerColor : SolidColor;
			if (collider.Shape == ColliderShape::Tiles)
			{
				lines.Begin(place, color);
				if (const TileMap* map = world.TryGet<TileMap>(entity))
					AddTiles(lines, collider, *map, shapes, isFlat);
				return;
			}
			if (IsOfMeshes(collider.Shape))
				finder.Find(entity, collider, sources);
			const ShownMeshes shown{shapes.Assets().Kept<SolidMeshes>(), sources};
			const Result<SolidShape> solid = Measure(collider, place, isFlat, &shown);
			if (!solid)
				return;
			vec3 position = solid->Position;
			if (isFlat)
				position.z = place[3].z; // Beside what it belongs to, also for whoever looks from the side.
			lines.Begin(ToMatrix({.Position = position, .Rotation = solid->Rotation}), color);
			AddSolid(lines, collider, *solid, isFlat);
			for (const PlacedMesh& mesh : solid->Meshes)
			{
				vec3 at = mesh.Position;
				if (isFlat)
					at.z = place[3].z;
				meshes.push_back({mesh.Solid, ToMatrix({at, mesh.Rotation, mesh.Scale}), color});
			}
		});
	AddMeshes(lines, meshes);
	world.Each<Joint>(
		[&](Entity entity, const Joint& joint) { AddJoint(lines, world, entity, joint, animations, isFlat); });
	return out;
}

} // namespace Engine::Editor
