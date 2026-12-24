#include "Editor/View/ColliderLines.h"

#include "Engine/Math/Outline.h"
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
	return out;
}

} // namespace Engine::Editor
