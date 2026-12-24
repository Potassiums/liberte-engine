#pragma once
// What is solid in the shape of a mesh: the hull around it, or its triangles as they are.
//
// Working these out takes time, up to seconds for a whole level. So it is done once for each mesh, without the size and
// the turn of the entities that have it, and kept beside the assets: a hundred equal crates share one hull, and a game
// that is begun again finds everything there.
#include "Engine/Assets/Asset.h"
#include "Engine/Math/Bounds.h"
#include "Engine/Modelling/ModellingComponents.h"
#include "Engine/Physics/PhysicsComponents.h"
#include "Engine/Render/Components.h"
#include "Engine/World/Transform.h"
#include "Engine/World/World.h"

#include <array>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace JPH
{
class Shape;
}

namespace Engine
{

// One of the meshes that a collider is made from.
struct MeshSource
{
	AssetId Asset;
	std::shared_ptr<const EditMesh> Edited; // In place of an asset.
	bool IsNamed = false;                   // By the collider, not shown by an entity.
	mat4 Place{1.0f};                       // From it to the entity with the collider.

	bool operator==(const MeshSource&) const = default;
};

// Finds the meshes of a Convex or a Mesh: the one that the collider names, or what its entity shows together with all
// below it that is not solid in a way of its own. Good for as long as a World::Lookup is.
class MeshFinder
{
public:
	explicit MeshFinder(const World& world);
	void Find(Entity entity, const Collider& collider, std::vector<MeshSource>& out) const;

private:
	void Add(Entity entity, const mat4& place, std::vector<MeshSource>& out) const;

	const World& m_World;
	World::Lookup<Transform> m_Transforms;
	World::Lookup<MeshRenderer> m_Renderers;
	World::Lookup<EditableMesh> m_Edited;
	World::Lookup<Collider> m_Colliders;
	World::Lookup<Body> m_Bodies;
	World::Lookup<Character> m_Characters;
};

struct SolidMesh
{
	using Line = std::array<uint32_t, 2>;

	std::vector<vec3> Points;
	std::vector<std::array<uint32_t, 3>> Triangles; // Counter-clockwise from the side that stops things. A hull: none.
	std::vector<Line> Edges;                        // Of a hull, and of the walls that a mesh is in a flat scene.
	std::vector<vec2> Outline;                      // Of a hull in a flat scene, which is nothing else.
	std::vector<vec4> Sides; // Of a hull: where each faces, and in W how far its farthest point is behind it.
	Bounds Box;
	std::string Remark; // What is wrong with the mesh, although it is solid: "3 triangles of the mesh ...".

	// What Jolt makes of it, as it is seen from the Origin in lengths of the Unit. These are not 0 and 1 only for what
	// lies far off, or is tiny or huge: Jolt counts with metres.
	std::shared_ptr<const JPH::Shape> Shape;
	vec3 Origin{0.0f};
	float Unit = 1;

	// How thick a hull is where it is thinnest, when it is stretched like this.
	float Thickness(const vec3& scale) const;
	// The lines to show it by, the most telling ones first: those at a border and where it is bent the most. Of long
	// ones that lie close together where it is round there are only some.
	const std::vector<Line>& Lines() const;

private:
	std::vector<Line> LinesOfHull() const;

	mutable std::vector<Line> m_Lines; // Made when they are first asked for.
};

struct PlacedMesh // Its points are first scaled, then turned, then moved.
{
	std::shared_ptr<const SolidMesh> Solid;
	vec3 Position{0.0f};
	quat Rotation{1.0f, 0.0f, 0.0f, 0.0f};
	vec3 Scale{1.0f};
};

class SolidMeshes
{
public:
	static constexpr const char* s_KeptName = "SolidMeshes"; // AssetView::Kept

	explicit SolidMeshes(AssetView& assets);

	struct Order
	{
		ColliderShape Shape = ColliderShape::Convex; // Or Mesh.
		bool IsLight = false;                        // Weighs nothing beside what else its body is made of.
		mat4 Place{1.0f};                            // From the collider's entity to wherever it is wanted.
		bool IsFlat = false;
		quat Stand{1.0f, 0.0f, 0.0f, 0.0f}; // How that is turned in the world. Only a flat scene asks for it.
	};
	// The message says what is wrong with the meshes, and what would be right: "its mesh ...".
	Result<std::vector<PlacedMesh>> Make(const Order& order, std::span<const MeshSource> sources);

	size_t CountMade() const { return m_MadeCount; } // How often something had to be worked out. For tests.

private:
	enum class Form : uint8_t
	{
		Hull,
		LightHull,
		Triangles,
		Outline, // A hull in a flat scene.
		Walls,   // Triangles in a flat scene: what one sees of them from the front.
	};
	struct Piece
	{
		const MeshSource* Source = nullptr;
		mat4 Place{1.0f};
	};
	struct Kept
	{
		std::vector<std::weak_ptr<const EditMesh>> Edited; // Once one of them is gone, nobody asks for this again.
		std::shared_ptr<const SolidMesh> Solid;
		std::string Problem; // In place of it.
		uint64_t LastUse = 0;
	};
	Result<std::shared_ptr<const SolidMesh>> Get(Form form, std::span<const Piece> pieces);
	void DropOld();

	AssetView& m_Assets;
	std::unordered_map<std::string, Kept> m_Kept; // By all that it was made from.
	uint64_t m_Uses = 0;
	size_t m_MadeCount = 0;
};

} // namespace Engine
