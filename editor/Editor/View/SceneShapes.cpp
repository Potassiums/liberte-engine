#include "Editor/View/SceneShapes.h"

#include "Engine/Animation/Skeleton.h"
#include "Engine/Assets/Material.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Render/Shaders/SharedTypes.hlsli"

#include <algorithm>

namespace Engine::Editor
{

void SceneShapes::DropWhatChanged()
{
	std::erase_if(m_EditedShapes, [](const auto& shape) { return shape.second.Source.expired(); });
	if (m_Revision == m_Assets.Revision())
		return;
	m_Revision = m_Assets.Revision();
	m_Shapes.clear();
	m_Looks.clear();
	m_Sheets.clear();
}

SceneShapes::Shape& SceneShapes::ShapeOf(const RenderThing& thing)
{
	if (thing.Edited)
	{
		const std::shared_ptr<const EditMesh>& source = thing.Edited->Content.Pointer();
		EditedShape& edited = m_EditedShapes[source.get()];
		if (edited.Source.lock() != source) // Another one may have come to lie where an old one was.
		{
			auto mesh = std::make_shared<const Mesh>(ToMesh(*thing.Edited->Content));
			edited = {source, {mesh->Box, {}, mesh, {}}};
		}
		return edited.Look;
	}
	const AssetId mesh = thing.Renderer->Mesh;
	const auto [found, isNew] = m_Shapes.try_emplace(mesh);
	if (isNew)
		if (const Result<std::shared_ptr<const Mesh>> loaded = m_Assets.Load<Mesh>(mesh))
			found->second = {(*loaded)->Box, (*loaded)->SkinJoints, nullptr, {}};
	return found->second;
}

const Mesh* SceneShapes::WholeOf(const RenderThing& thing, Shape& shape)
{
	if (!shape.Whole)
		if (const Result<std::shared_ptr<const Mesh>> loaded = m_Assets.Load<Mesh>(thing.Renderer->Mesh))
			shape.Whole = *loaded;
	return shape.Whole.get();
}

SceneShapes::Look SceneShapes::LookOf(AssetId material)
{
	const auto [found, isNew] = m_Looks.try_emplace(material);
	if (isNew && material)
		if (const Result<std::shared_ptr<const Material>> loaded = m_Assets.Load<Material>(material))
			found->second = {(*loaded)->IsTwoSided, (*loaded)->Mode == MaterialMode::Transparent};
	return found->second;
}

const SheetShape& SceneShapes::SheetOf(AssetId texture)
{
	DropWhatChanged();
	const auto [found, isNew] = m_Sheets.try_emplace(texture);
	SheetShape& out = found->second;
	if (!isNew)
		return out;
	const Result<std::shared_ptr<const Texture>> loaded = texture ? m_Assets.Load<Texture>(texture) : Error{};
	if (!loaded)
	{
		out.Frames.emplace_back();
		return out;
	}
	out.Sheet = (*loaded)->Settings.Sheet;
	out.Picture = (*loaded)->Size();
	out.Frames = ShapesOf(**loaded);
	const std::vector<uint8_t>& pixels = (*loaded)->Picture.Pixels;
	for (size_t i = 3; i < pixels.size(); i += 4)
		out.Opacity.push_back(pixels[i]);
	if (std::ranges::all_of(out.Opacity, [](uint8_t opacity) { return opacity == 255; }))
		out.Opacity = {};
	return out;
}

Bounds SceneShapes::BoundsOf(const RenderScene& scene, const RenderThing& thing, const mat4& toSpace)
{
	DropWhatChanged();
	const Shape& shape = ShapeOf(thing);
	if (shape.Box.IsEmpty())
		return {};
	if (shape.SkinJoints.empty() || thing.Character < 0)
		return Transformed(shape.Box, toSpace * thing.WorldFromLocal);
	const RenderCharacter& character = scene.Characters[static_cast<size_t>(thing.Character)];
	const std::vector<int> joints = BindSkin(shape.SkinJoints, *character.Joints);
	return Transformed(
		BoxOf(shape.SkinJoints, joints, character.Places, shape.Box), toSpace * character.WorldFromModel);
}

FlatQuad SceneShapes::QuadOfTile(const RenderFlat& map)
{
	const vec2 size = CellSizeOf(*map.Map, ShownShape(SheetOf(map.Map->Texture).Frames, 0));
	return {vec3(map.WorldFromLocal[3]), vec3(map.WorldFromLocal[0]) * size.x, vec3(map.WorldFromLocal[1]) * size.y};
}

Bounds SceneShapes::BoundsOf(const RenderFlat& flat)
{
	FlatQuad quad;
	if (flat.Sprite)
		quad = QuadOf(
			*flat.Sprite, ShownShape(SheetOf(flat.Sprite->Texture).Frames, flat.Sprite->Frame), flat.WorldFromLocal);
	else if (flat.Map->IsEmpty())
		return {};
	else
	{
		const auto [first, last] = flat.Map->Extent();
		quad = QuadOfTile(flat);
		quad.Corner += quad.Right * static_cast<float>(first.x) + quad.Up * static_cast<float>(first.y);
		quad.Right *= static_cast<float>(last.x - first.x + 1);
		quad.Up *= static_cast<float>(last.y - first.y + 1);
	}
	Bounds box;
	for (const vec3 corner :
		{quad.Corner, quad.Corner + quad.Right, quad.Corner + quad.Up, quad.Corner + quad.Right + quad.Up})
		box.Add(corner);
	return box;
}

Bounds SceneShapes::BoundsOf(const RenderScene& scene)
{
	Bounds all;
	for (const RenderThing& thing : scene.Things)
		if (const Bounds box = BoundsOf(scene, thing); !box.IsEmpty())
			all.Add(box);
	for (const RenderFlat& flat : scene.Flats)
		if (const Bounds box = BoundsOf(flat); !box.IsEmpty())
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
	const RenderScene& scene, const Ray& ray, const quat& eye, const std::function<bool(Entity)>& isIn)
{
	DropWhatChanged();
	std::optional<SurfaceHit> best;
	float farthest = std::numeric_limits<float>::infinity();
	for (const RenderThing& thing : scene.Things)
	{
		float enter = 0, leave = 0;
		if ((isIn && !isIn(thing.Source)) || !HitBox(ray, BoundsOf(scene, thing), enter, leave) || enter > farthest)
			continue;
		Shape& shape = ShapeOf(thing);
		const Mesh* whole = WholeOf(thing, shape);
		if (!whole)
			continue;
		const Mesh& mesh = *whole;
		if (shape.Parts.empty())
			for (const MeshPart& part : mesh.Parts)
				shape.Parts.emplace_back(
					mesh.Positions, std::span(mesh.Indices).subspan(part.FirstIndex, part.IndexCount));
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
			const HitSides sides = LookOf(i < others.size() && others[i] ? others[i] : part.Material).IsTwoSided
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
	HitFlats(scene, ray, eye, isIn, best);
	return best;
}

bool SceneShapes::IsTransparent(const RenderThing& thing)
{
	const Mesh* mesh = WholeOf(thing, ShapeOf(thing));
	const std::vector<AssetId>& others = thing.Renderer->Materials;
	for (size_t i = 0; mesh && i < mesh->Parts.size(); i++)
		if (mesh->Parts[i].IndexCount > 0 &&
			LookOf(i < others.size() && others[i] ? others[i] : mesh->Parts[i].Material).IsTransparent)
			return true;
	return false;
}

bool SceneShapes::IsSolidAt(const RenderFlat& flat, vec2 at)
{
	const SheetShape& sheet = SheetOf(flat.Sprite ? flat.Sprite->Texture : flat.Map->Texture);
	int number = 0;
	vec2 place = at; // In the frame, from its lower left corner.
	float opacity = 1;
	if (flat.Sprite)
	{
		number = flat.Sprite->Frame;
		opacity = flat.Sprite->Color.a;
	}
	else
	{
		const vec2 cell = glm::floor(at);
		const int packed = flat.Map->At(ivec2(cell));
		if (packed == Tile::Nothing)
			return false;
		const Tile tile = Tile::Unpack(packed);
		number = tile.Frame;
		opacity = flat.Map->Color.a;
		place = PlaceInFrame(tile, at - cell);
	}
	const std::optional<SpriteFrame> frame =
		sheet.IsPlain() ? std::nullopt : sheet.Sheet.FrameAt(number, sheet.Picture);
	if (frame && !sheet.Opacity.empty()) // What has no frame is checkered all over.
	{
		vec2 pixel = vec2(place.x, 1 - place.y) * frame->Size;
		if (flat.Sprite)
			pixel = PlaceInFrame(*flat.Sprite, *frame, sheet.Sheet.PixelsPerMetre, vec2(place.x, 1 - place.y));
		const uvec2 whole(frame->At + glm::clamp(glm::floor(pixel), vec2(0), frame->Size - 1.0f));
		opacity *= static_cast<float>(sheet.Opacity[size_t(whole.y) * sheet.Picture.x + whole.x]) / 255;
	}
	return opacity >= Shaders::LeastSolid;
}

std::vector<vec3> SceneShapes::EdgesOf(const RenderFlat& flat)
{
	const SpriteRenderer& sprite = *flat.Sprite;
	const SheetShape& sheet = SheetOf(sprite.Texture);
	const FlatQuad quad = QuadOf(sprite, ShownShape(sheet.Frames, sprite.Frame), flat.WorldFromLocal);
	std::vector<vec3> out;
	const auto add = [&](float left, float right, float up)
	{
		for (const float along : {left, right})
			out.push_back(quad.Corner + quad.Right * along + quad.Up * up);
	};
	const std::optional<SpriteFrame> frame =
		sheet.Opacity.empty() ? std::nullopt : sheet.Sheet.FrameAt(sprite.Frame, sheet.Picture);
	if (frame && sprite.Fill == SpriteFill::Stretched)
	{
		const uvec2 at(frame->At), size(frame->Size);
		const float least = Shaders::LeastSolid * 255 / std::max(sprite.Color.a, 1e-3f);
		for (uint32_t y = 0; y < size.y; y++)
		{
			const auto row = std::span(sheet.Opacity).subspan(size_t(at.y + y) * sheet.Picture.x + at.x, size.x);
			const auto isSolid = [&](uint8_t opacity) { return static_cast<float>(opacity) >= least; };
			const auto first = std::ranges::find_if(row, isSolid);
			if (first == row.end())
				continue;
			const auto last = std::ranges::find_if(row.rbegin(), row.rend(), isSolid).base();
			for (const uint32_t edge : {y, y + 1})
				add(static_cast<float>(first - row.begin()) / frame->Size.x,
					static_cast<float>(last - row.begin()) / frame->Size.x,
					1 - static_cast<float>(edge) / frame->Size.y);
		}
	}
	if (out.empty())
		for (const float up : {0.0f, 1.0f})
			add(0, 1, up);
	return out;
}

// They cannot be told apart by their distance alone, as everything solid: what is drawn last is what is seen.
void SceneShapes::HitFlats(const RenderScene& scene, const Ray& ray, const quat& eye,
	const std::function<bool(Entity)>& isIn, std::optional<SurfaceHit>& best)
{
	struct Candidate
	{
		const RenderFlat* Flat;
		SurfaceHit Hit;
	};
	std::vector<Candidate> candidates;
	const float farthest = best ? best->Distance : std::numeric_limits<float>::infinity();
	bool isFlatScene = true;
	for (const RenderFlat& flat : scene.Flats)
	{
		const FlatQuad quad =
			flat.Sprite ? QuadOf(*flat.Sprite, ShownShape(SheetOf(flat.Sprite->Texture).Frames, flat.Sprite->Frame),
							  flat.WorldFromLocal)
						: QuadOfTile(flat);
		isFlatScene &= IsFlat(quad);
		const vec3 normal = glm::cross(quad.Right, quad.Up);
		const float speed = glm::dot(normal, ray.Direction), size = glm::dot(normal, normal);
		if ((isIn && !isIn(flat.Source)) || !(size > 0) || speed == 0)
			continue;
		const float distance = glm::dot(quad.Corner - ray.From, normal) / speed;
		if (!(distance >= 0 && distance < farthest))
			continue;
		const vec3 place = ray.From + ray.Direction * distance, way = place - quad.Corner;
		// How far along both sides, which need not be square to each other.
		const vec2 at(
			glm::dot(glm::cross(way, quad.Up), normal) / size, glm::dot(glm::cross(quad.Right, way), normal) / size);
		if (flat.Sprite && (at.x < 0 || at.y < 0 || at.x > 1 || at.y > 1))
			continue;
		if (std::max(std::abs(at.x), std::abs(at.y)) > static_cast<float>(Tile::FarthestCell) || !IsSolidAt(flat, at))
			continue;
		candidates.push_back(
			{&flat, {flat.Source, place, normal / (std::sqrt(size) * (speed > 0 ? -1.0f : 1.0f)), distance}});
	}
	if (candidates.empty())
		return;
	if (candidates.size() > 1 && isFlatScene)
		isFlatScene =
			std::ranges::none_of(scene.Things, [&](const RenderThing& thing) { return IsTransparent(thing); });
	const vec3 axis = DepthAxis(eye * vec3(0, 0, -1), isFlatScene), up = eye * vec3(0, 1, 0);
	const auto last = std::ranges::max_element(candidates, {},
		[&](const Candidate& candidate)
		{
			const RenderFlat& flat = *candidate.Flat;
			const vec3 away = vec3(flat.WorldFromLocal[3]) - ray.From;
			return KeyOf({.Layer = flat.Sprite ? flat.Sprite->Layer : flat.Map->Layer,
				.Depth = glm::dot(away, axis),
				.Height = glm::dot(away, up),
				.SortsByHeight = flat.Sprite && flat.Sprite->SortsByHeight,
				.Rank = flat.Order});
		});
	best = last->Hit;
}

} // namespace Engine::Editor
