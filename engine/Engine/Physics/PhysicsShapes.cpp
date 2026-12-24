#include "Engine/Physics/PhysicsShapes.h"

#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/ScaledShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>

#include <algorithm>
#include <format>

namespace Engine
{

namespace
{

// Rounds the corners a little, which makes things roll and slide better. Never so much that one sees it.
float Rounding(vec3 half)
{
	return std::min(JPH::cDefaultConvexRadius, std::min({half.x, half.y, half.z}) * 0.1f);
}

JPH::Ref<JPH::ConvexShape> Finish(JPH::Ref<JPH::ConvexShape> shape, const Collider& collider, uint64_t userData)
{
	shape->SetUserData(userData);
	// The mass of a body is spread over all that is solid of it.
	shape->SetDensity(collider.IsTrigger ? 1e-3f : 1000.0f);
	return shape;
}

Result<JPH::Ref<JPH::ConvexShape>> MakeHull(std::span<const vec2> points, float depth, float rounding)
{
	JPH::Array<JPH::Vec3> corners;
	for (const vec2& point : points)
		for (const float z : {-depth, depth})
			corners.push_back({point.x, point.y, z});
	const JPH::ConvexHullShapeSettings settings(corners, rounding);
	const JPH::Shape::ShapeResult made = settings.Create();
	if (made.HasError())
		return Error{std::format("cannot be made solid: {}", std::string_view(made.GetError()))};
	return JPH::Ref<JPH::ConvexShape>(static_cast<JPH::ConvexShape*>(made.Get().GetPtr()));
}

PlacedShape MakeMeshes(std::span<const PlacedMesh> meshes, const ShapeOrder& order)
{
	std::vector<PlacedShape> all;
	for (const PlacedMesh& mesh : meshes)
	{
		const SolidMesh& solid = *mesh.Solid;
		const vec3 scale = mesh.Scale * solid.Unit;
		PlacedShape placed{
			solid.Shape.get(), mesh.Position + mesh.Rotation * (mesh.Scale * solid.Origin), mesh.Rotation};
		// The only one needs a shape of its own around it in any case, which tells whose it is.
		if (meshes.size() == 1 || scale != vec3(1))
			placed.Shape = new JPH::ScaledShape(solid.Shape.get(), ToJolt(scale));
		all.push_back(placed);
	}
	PlacedShape out = all.size() == 1 ? all[0] : PlacedShape{Join(all)};
	for (const PlacedMesh& mesh : meshes)
		if (order.Remark && order.Remark->empty())
			*order.Remark = mesh.Solid->Remark;
	const_cast<JPH::Shape&>(*out.Shape).SetUserData(order.UserData); // It was made just now, and nobody else has it.
	return out;
}

} // namespace

Result<PlacedShape> MakeShape(const Collider& collider, const ShapeOrder& order)
{
	const Result<SolidShape> measured = Measure(collider, order.Place, order.IsFlat, order.Meshes);
	if (!measured)
		return measured.GetError();
	const SolidShape& solid = *measured;
	const float radius = solid.Radius - order.Shrink;
	JPH::Ref<JPH::ConvexShape> shape;
	switch (solid.Shape)
	{
	case ColliderShape::Box:
	{
		const vec3 half = solid.Half - order.Shrink;
		shape = new JPH::BoxShape(ToJolt(half), Rounding(half));
		break;
	}
	case ColliderShape::Sphere:
		shape = new JPH::SphereShape(radius);
		break;
	case ColliderShape::Capsule:
		shape = new JPH::CapsuleShape(solid.Straight, radius);
		break;
	case ColliderShape::Polygon:
	case ColliderShape::Tiles: // Those have been refused.
	{
		Result<JPH::Ref<JPH::ConvexShape>> hull = MakeHull(solid.Points, solid.Half.z, Rounding(solid.Half));
		if (!hull)
			return Error{"its Collider " + hull.GetError().Message};
		shape = hull.Take();
		break;
	}
	case ColliderShape::Convex:
	case ColliderShape::Mesh:
		return MakeMeshes(solid.Meshes, order);
	}
	PlacedShape out{nullptr, solid.Position, solid.Rotation};
	out.Shape = Finish(shape, collider, order.UserData);
	return out;
}

float RoomAround(const SolidShape& solid)
{
	const float smallest =
		solid.Shape == ColliderShape::Box ? std::min({solid.Half.x, solid.Half.y, solid.Half.z}) : solid.Radius;
	return std::min(0.02f, smallest * 0.1f);
}

JPH::RefConst<JPH::Shape> Join(std::span<const PlacedShape> shapes)
{
	if (shapes.empty())
		return nullptr;
	if (shapes.size() == 1)
	{
		const PlacedShape& only = shapes[0];
		if (only.Position == vec3(0) && only.Rotation == quat(1, 0, 0, 0))
			return only.Shape;
		return new JPH::RotatedTranslatedShape(ToJolt(only.Position), ToJolt(only.Rotation), only.Shape);
	}
	JPH::StaticCompoundShapeSettings all;
	for (const PlacedShape& shape : shapes)
		all.AddShape(ToJolt(shape.Position), ToJolt(shape.Rotation), shape.Shape);
	const JPH::Shape::ShapeResult made = all.Create();
	assert(made.IsValid());
	return made.Get();
}

uint64_t UserDataAt(const JPH::Shape& whole, const JPH::SubShapeID& at)
{
	if (const uint64_t own = whole.GetSubShapeUserData(at))
		return own;
	const JPH::Shape* shape = &whole;
	JPH::SubShapeID rest = at;
	while (shape->GetUserData() == 0)
		if (shape->GetType() == JPH::EShapeType::Compound)
		{
			const auto& compound = static_cast<const JPH::CompoundShape&>(*shape);
			const JPH::SubShapeID here = rest;
			shape = compound.GetSubShape(compound.GetSubShapeIndexFromID(here, rest)).mShape;
		}
		else if (shape->GetType() == JPH::EShapeType::Decorated)
			shape = static_cast<const JPH::DecoratedShape&>(*shape).GetInnerShape();
		else
			break;
	return shape->GetUserData();
}

bool TilesShape::IsOld(const TileMap& map, vec2 cellSize) const
{
	return cellSize != m_CellSize ||
		   !std::ranges::equal(map.Chunks, m_Squares, [](const TileChunk& chunk, const Square& square)
			   { return chunk.X == square.Tiles.X && chunk.Y == square.Tiles.Y && chunk.Tiles == square.Tiles.Tiles; });
}

Result<PlacedShape> TilesShape::Make(
	const TileMap& map, vec2 cellSize, const SolidTiles& solids, const Collider& collider, const ShapeOrder& order)
{
	const Placement place = FromMatrix(order.Place);
	const vec2 cell = cellSize * vec2(place.Scale);
	const float depth = order.IsFlat ? std::max(std::abs(cell.x), std::abs(cell.y)) * TileChunk::Size / 2
									 : collider.Size.z * std::abs(place.Scale.z) / 2;
	std::vector<Square> before = std::move(m_Squares);
	if (cellSize != m_CellSize || place.Scale != m_Scale)
		before.clear();
	m_CellSize = cellSize;
	m_Scale = place.Scale;
	m_Squares.clear();
	if (!IsSound(vec3(cell, depth)))
		return Error{"the cells of its TileMap have a size that nothing can have"};
	if (std::min({std::abs(cell.x), std::abs(cell.y), depth}) < s_SmallestSolid)
		return Error{std::format("the cells of its TileMap are too small to be solid: {:.4g} x {:.4g} m",
			std::abs(cell.x), std::abs(cell.y))};

	std::vector<SolidPiece> pieces;
	std::vector<PlacedShape> parts, all;
	size_t next = 0; // Of those there were, which are in the same order.
	const auto isEarlier = [](const TileChunk& a, const TileChunk& b)
	{ return std::pair(a.Y, a.X) < std::pair(b.Y, b.X); };
	for (const TileChunk& chunk : map.Chunks)
	{
		while (next < before.size() && isEarlier(before[next].Tiles, chunk))
			next++;
		if (next < before.size() && !isEarlier(chunk, before[next].Tiles))
		{
			Square& old = before[next++];
			if (old.Tiles.Tiles == chunk.Tiles)
			{
				if (old.Shape.Shape)
					all.push_back(old.Shape);
				m_Squares.push_back(std::move(old));
				continue;
			}
		}
		pieces.clear();
		solids.PiecesOf(chunk, pieces);
		parts.clear();
		// The middle of the square: places count from there, so that they are exact however far away it is.
		const vec2 middle = (vec2(chunk.X, chunk.Y) + 0.5f) * static_cast<float>(TileChunk::Size);
		if (!IsSound(vec3(middle * cell, 0)))
			pieces.clear(); // Nobody comes that far.
		for (const SolidPiece& piece : pieces)
		{
			PlacedShape part;
			if (piece.Points.empty())
			{
				const vec2 half = glm::abs(piece.To - piece.From) * glm::abs(cell) / 2.0f;
				// Sharp corners: where two pieces meet there must be no groove.
				part.Shape = Finish(new JPH::BoxShape({half.x, half.y, depth}, 0), collider, order.UserData);
				part.Position = vec3(((piece.From + piece.To) / 2.0f - middle) * cell, 0);
			}
			else
			{
				std::vector<vec2> points;
				for (const vec2& point : piece.Points)
					points.push_back((point - middle) * cell);
				Result<JPH::Ref<JPH::ConvexShape>> hull = MakeHull(points, depth, 0);
				if (!hull)
					return Error{std::format("the tile at {}, {} {}", std::floor(piece.From.x),
						std::floor(piece.From.y), hull.GetError().Message)};
				part.Shape = Finish(hull.Take(), collider, order.UserData);
			}
			parts.push_back(part);
		}
		Square square{chunk, {}};
		if (!parts.empty())
		{
			square.Shape = parts.size() == 1 ? parts[0] : PlacedShape{Join(parts)};
			square.Shape.Position += vec3(middle * cell, 0);
			all.push_back(square.Shape);
		}
		m_Squares.push_back(std::move(square));
	}
	PlacedShape out{Join(all), place.Position, place.Rotation};
	if (order.IsFlat)
		out.Position.z = 0;
	return out;
}

} // namespace Engine
