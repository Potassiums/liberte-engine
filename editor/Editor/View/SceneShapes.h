#pragma once
// How large the things in a scene are, and which of them a ray hits first: exactly, by their triangles, characters as
// they stand at the moment, and sprites where their pictures are not empty. Needs no graphics card.
#include "Engine/Math/TriangleTree.h"
#include "Engine/Modelling/ModellingComponents.h"
#include "Engine/Render/RenderScene.h"
#include "Engine/Render/SpriteShape.h"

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

// A texture as sprites and tiles use it.
struct SheetShape
{
	SpriteSheet Sheet;
	uvec2 Picture{0};               // 0, 0: there is none, or it cannot be read. Then there is one plain frame.
	std::vector<FrameShape> Frames; // By their numbers.
	std::vector<uint8_t> Opacity;   // Of each pixel of the picture. Empty: all are opaque.

	bool IsPlain() const { return Picture.x == 0; }
};

class SceneShapes
{
public:
	explicit SceneShapes(AssetDatabase& assets)
		: m_Assets(assets)
	{
	}

	AssetDatabase& Assets() { return m_Assets; }

	// The box around it in the world. Empty: its mesh cannot be read or has nothing in it.
	// The box is along the axes of the world, or of whatever `toSpace` leads to from there.
	Bounds BoundsOf(const RenderScene& scene, const RenderThing& thing, const mat4& toSpace = mat4(1.0f));
	Bounds BoundsOf(const RenderFlat& flat);
	Bounds BoundsOf(const RenderScene& scene); // Around everything.
	// What of the scene the renderer would show there to an eye with this rotation. `isIn` leaves things out: what is
	// dragged is not in its own way.
	std::optional<SurfaceHit> Hit(const RenderScene& scene, const Ray& ray, const quat& eye = quat(1, 0, 0, 0),
		const std::function<bool(Entity)>& isIn = {});
	const SheetShape& SheetOf(AssetId texture); // Until the next call of anything here.
	// Points in the world that enclose what is not empty in its picture: of each row of pixels the ends. Of what is
	// larger than its picture, because it is Sliced or Tiled, the corners.
	std::vector<vec3> EdgesOf(const RenderFlat& sprite);

private:
	struct Shape // Of all meshes the boxes are kept, but only of those a ray came near everything else.
	{
		Bounds Box;
		std::vector<SkinJoint> SkinJoints;
		std::shared_ptr<const Mesh> Whole;
		std::vector<TriangleTree> Parts;
	};
	struct Look
	{
		bool IsTwoSided = false;
		bool IsTransparent = false;
	};
	Shape& ShapeOf(const RenderThing& thing);
	const Mesh* WholeOf(const RenderThing& thing, Shape& shape); // Null: it cannot be read.
	Look LookOf(AssetId material);
	bool IsTransparent(const RenderThing& thing);
	FlatQuad QuadOfTile(const RenderFlat& map);      // Of the cell 0, 0.
	bool IsSolidAt(const RenderFlat& flat, vec2 at); // From 0, 0 to 1, 1 in a sprite, in cells of a map.
	void HitFlats(const RenderScene& scene, const Ray& ray, const quat& eye, const std::function<bool(Entity)>& isIn,
		std::optional<SurfaceHit>& best);
	// Corners as the character stands.
	static std::vector<vec3> PlacedCorners(
		const Mesh& mesh, const std::vector<int>& joints, const std::vector<mat4>& places);
	void DropWhatChanged();

	AssetDatabase& m_Assets;
	uint64_t m_Revision = 0;
	std::unordered_map<AssetId, Shape> m_Shapes;
	struct EditedShape
	{
		std::weak_ptr<const EditMesh> Source;
		Shape Look;
	};
	std::unordered_map<const EditMesh*, EditedShape> m_EditedShapes;
	std::unordered_map<AssetId, Look> m_Looks;
	std::unordered_map<AssetId, SheetShape> m_Sheets;
};

} // namespace Engine::Editor
