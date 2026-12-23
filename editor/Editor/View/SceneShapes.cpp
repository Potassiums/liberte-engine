#include "Editor/View/SceneShapes.h"

#include "Engine/Animation/Skeleton.h"
#include "Engine/Assets/Material.h"

namespace Engine::Editor
{

void SceneShapes::DropWhatChanged()
{
	if (m_Revision == m_Assets.Revision())
		return;
	m_Revision = m_Assets.Revision();
	m_Shapes.clear();
	m_TwoSided.clear();
}

SceneShapes::Shape& SceneShapes::ShapeOf(AssetId mesh)
{
	const auto [found, isNew] = m_Shapes.try_emplace(mesh);
	if (isNew)
		if (const Result<std::shared_ptr<const Mesh>> loaded = m_Assets.Load<Mesh>(mesh))
			found->second = {(*loaded)->Box, (*loaded)->SkinJoints, nullptr, {}};
	return found->second;
}

bool SceneShapes::IsTwoSided(AssetId material)
{
	const auto [found, isNew] = m_TwoSided.try_emplace(material, false);
	if (isNew && material)
		if (const Result<std::shared_ptr<const Material>> loaded = m_Assets.Load<Material>(material))
			found->second = (*loaded)->IsTwoSided;
	return found->second;
}

Bounds SceneShapes::BoundsOf(const RenderScene& scene, const RenderThing& thing)
{
	DropWhatChanged();
	const Shape& shape = ShapeOf(thing.Renderer->Mesh);
	if (shape.Box.IsEmpty())
		return {};
	if (shape.SkinJoints.empty() || thing.Character < 0)
		return Transformed(shape.Box, thing.WorldFromLocal);
	const RenderCharacter& character = scene.Characters[static_cast<size_t>(thing.Character)];
	const std::vector<int> joints = BindSkin(shape.SkinJoints, *character.Joints);
	return Transformed(BoxOf(shape.SkinJoints, joints, character.Places, shape.Box), character.WorldFromModel);
}

Bounds SceneShapes::BoundsOf(const RenderScene& scene)
{
	Bounds all;
	for (const RenderThing& thing : scene.Things)
		if (const Bounds box = BoundsOf(scene, thing); !box.IsEmpty())
			all.Add(box);
	return all;
}

std::vector<vec3> SceneShapes::PlacedCorners(
	const Mesh& mesh, const std::vector<int>& joints, const std::vector<mat4>& places)
{
	std::vector<mat4> moves;
	for (size_t i = 0; i < mesh.SkinJoints.size(); i++)
		moves.push_back(PlaceOf(mesh.SkinJoints[i], joints[i], places));
	std::vector<vec3> corners(mesh.Positions.size());
	for (size_t i = 0; i < corners.size(); i++)
		for (size_t j = 0; j < 4; j++)
			if (const uint16_t weight = mesh.Skin[i].Weights[j])
				corners[i] += vec3(moves[mesh.Skin[i].Joints[j]] * vec4(mesh.Positions[i], 1)) * (weight / 65535.0f);
	return corners;
}

std::optional<SurfaceHit> SceneShapes::Hit(
	const RenderScene& scene, const Ray& ray, const std::function<bool(Entity)>& isIn)
{
	DropWhatChanged();
	std::optional<SurfaceHit> best;
	float farthest = std::numeric_limits<float>::infinity();
	for (const RenderThing& thing : scene.Things)
	{
		float enter = 0, leave = 0;
		if ((isIn && !isIn(thing.Source)) || !HitBox(ray, BoundsOf(scene, thing), enter, leave) || enter > farthest)
			continue;
		Shape& shape = ShapeOf(thing.Renderer->Mesh);
		if (!shape.Whole)
		{
			const Result<std::shared_ptr<const Mesh>> loaded = m_Assets.Load<Mesh>(thing.Renderer->Mesh);
			if (!loaded)
				continue;
			shape.Whole = *loaded;
			for (const MeshPart& part : shape.Whole->Parts)
				shape.Parts.emplace_back(
					shape.Whole->Positions, std::span(shape.Whole->Indices).subspan(part.FirstIndex, part.IndexCount));
		}
		const Mesh& mesh = *shape.Whole;
		const RenderCharacter* character = mesh.Skin.empty() || thing.Character < 0
											   ? nullptr
											   : &scene.Characters[static_cast<size_t>(thing.Character)];
		std::vector<vec3> placed;
		if (character)
			placed = PlacedCorners(mesh, BindSkin(mesh.SkinJoints, *character->Joints), character->Places);
		const std::vector<vec3>& positions = character ? placed : mesh.Positions;
		const mat4& toWorld = character ? character->WorldFromModel : thing.WorldFromLocal;
		if (glm::determinant(mat3(toWorld)) == 0)
			continue; // Scaled to nothing.
		const Ray inside = Transformed(ray, glm::inverse(toWorld));

		for (size_t i = 0; i < mesh.Parts.size(); i++)
		{
			const MeshPart& part = mesh.Parts[i];
			const std::vector<AssetId>& others = thing.Renderer->Materials;
			const HitSides sides = IsTwoSided(i < others.size() && others[i] ? others[i] : part.Material)
									   ? HitSides::Both
									   : HitSides::Front;
			const std::span<const uint32_t> indices = std::span(mesh.Indices).subspan(part.FirstIndex, part.IndexCount);
			std::optional<RayHit> hit;
			if (!character)
				hit = shape.Parts[i].Hit(positions, indices, inside, sides, farthest);
			else // A tree would hold only for this very moment, and takes longer to make than to try them all.
				for (uint32_t t = 0; t < indices.size() / 3; t++)
				{
					const std::optional<RayHit> one = HitTriangle(inside, positions[indices[t * 3]],
						positions[indices[t * 3 + 1]], positions[indices[t * 3 + 2]], sides);
					if (one && one->Distance < (hit ? hit->Distance : farthest))
						hit = {t, one->Distance, one->IsFront};
				}
			if (!hit || hit->Distance >= farthest)
				continue;
			farthest = hit->Distance;
			std::array<vec3, 3> corner;
			for (size_t c = 0; c < 3; c++)
				corner[c] = vec3(toWorld * vec4(positions[indices[hit->Triangle * 3 + c]], 1));
			const vec3 normal = glm::cross(corner[1] - corner[0], corner[2] - corner[0]);
			const float length = glm::length(normal);
			best = SurfaceHit{thing.Source, ray.From + ray.Direction * farthest, {0, 1, 0}, farthest};
			if (length > 0)
				best->Normal = normal / (glm::dot(normal, ray.Direction) > 0 ? -length : length);
		}
	}
	return best;
}

} // namespace Engine::Editor
