#pragma once
// How large the things in a scene are, and which of them a ray hits first: exactly, by their triangles, and characters
// as they stand at the moment. Needs no graphics card.
#include "Engine/Math/TriangleTree.h"
#include "Engine/Render/RenderScene.h"

#include <functional>
#include <unordered_map>

namespace Engine::Editor
{

struct SurfaceHit
{
	Entity Thing = Entity::None;
	vec3 Position{0.0f};
	vec3 Normal{0.0f, 1.0f, 0.0f}; // Towards where the ray came from.
	float Distance = 0;            // In lengths of the ray's direction.
};

class SceneShapes
{
public:
	explicit SceneShapes(AssetDatabase& assets)
		: m_Assets(assets)
	{
	}

	// The box around it in the world. Empty: its mesh cannot be read or has nothing in it.
	Bounds BoundsOf(const RenderScene& scene, const RenderThing& thing);
	Bounds BoundsOf(const RenderScene& scene); // Around everything.
	// What of the scene the renderer would show there. `isIn` leaves things out: what is dragged is not in its own way.
	std::optional<SurfaceHit> Hit(
		const RenderScene& scene, const Ray& ray, const std::function<bool(Entity)>& isIn = {});

private:
	struct Shape // Of all meshes the boxes are kept, but only of those a ray came near everything else.
	{
		Bounds Box;
		std::vector<SkinJoint> SkinJoints;
		std::shared_ptr<const Mesh> Whole;
		std::vector<TriangleTree> Parts;
	};
	Shape& ShapeOf(AssetId mesh);
	bool IsTwoSided(AssetId material);
	// Corners as the character stands.
	static std::vector<vec3> PlacedCorners(
		const Mesh& mesh, const std::vector<int>& joints, const std::vector<mat4>& places);
	void DropWhatChanged();

	AssetDatabase& m_Assets;
	uint64_t m_Revision = 0;
	std::unordered_map<AssetId, Shape> m_Shapes;
	std::unordered_map<AssetId, bool> m_TwoSided;
};

} // namespace Engine::Editor
