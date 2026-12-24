#pragma once
// Makes Jolt's shapes from our colliders.
#include "Engine/Physics/JoltTypes.h"
#include "Engine/Physics/SolidShape.h"
#include "Engine/Physics/SolidTiles.h"

#include <span>
#include <vector>

namespace Engine
{

struct PlacedShape
{
	JPH::RefConst<JPH::Shape> Shape;
	vec3 Position{0.0f};
	quat Rotation{1.0f, 0.0f, 0.0f, 0.0f};
};

struct ShapeOrder
{
	mat4 Place{1.0f}; // From the entity with the collider to the body.
	bool IsFlat = false;
	uint64_t UserData = 0; // The shape and all its pieces tell it to whoever hits them.
	float Shrink = 0;      // Smaller by this on all sides. Not of what is made from meshes.
	const ShownMeshes* Meshes = nullptr;
	std::string* Remark = nullptr; // Gets what is wrong with the meshes, although they are solid.
};

// Not of Tiles. The message says what is wrong with the entity: "its Collider ...".
Result<PlacedShape> MakeShape(const Collider& collider, const ShapeOrder& order);
// How much a figure of this shape may be smaller than it, so that it can keep that distance from everything.
float RoomAround(const SolidShape& solid);

// Of a map of tiles. It keeps the shape of each square of the map, so that a change of a few tiles costs little.
class TilesShape
{
public:
	// Whether anything is another than when it was made last.
	bool IsOld(const TileMap& map, vec2 cellSize) const;
	Result<PlacedShape> Make(
		const TileMap& map, vec2 cellSize, const SolidTiles& solids, const Collider& collider, const ShapeOrder& order);

private:
	struct Square
	{
		TileChunk Tiles;
		PlacedShape Shape; // Without one: nothing of it is solid.
	};

	std::vector<Square> m_Squares; // In the order of the map's chunks.
	vec2 m_CellSize{0.0f};
	vec3 m_Scale{0.0f};
};

// Null if there are none.
JPH::RefConst<JPH::Shape> Join(std::span<const PlacedShape> shapes);
// The UserData of the collider that a place on a joined shape belongs to. What Jolt itself tells is that of the
// innermost piece, which many colliders share if it was made from a mesh. The next shape around it then has it.
uint64_t UserDataAt(const JPH::Shape& whole, const JPH::SubShapeID& at);

} // namespace Engine
