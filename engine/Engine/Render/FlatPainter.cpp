#include "Engine/Render/FlatPainter.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

#include "Shaders/SpriteSpriteMaskPixel.h"
#include "Shaders/SpriteSpritePixel.h"
#include "Shaders/SpriteSpriteVertex.h"

namespace Engine
{

static_assert(sizeof(Shaders::SpriteData) == 64 && sizeof(Shaders::FrameData) == 32);
static_assert(Shaders::TilesAcross == TileChunk::Size && Shaders::TileFrame == Tile::MostFrames - 1);
static_assert(static_cast<uint32_t>(Tile::Nothing) == Shaders::NoTile);

namespace
{

// A number of sixteen bits, for colours: nothing below zero.
uint32_t HalfOf(float value)
{
	const float scaled =
		std::min(std::max(0.0f, value), 65504.0f) * 0x1p-112f; // So the exponent begins at the same one.
	return (std::bit_cast<uint32_t>(scaled) + 0x1000) >> 13;
}

uvec2 PackColor(const vec4& color)
{
	return {HalfOf(color.r) | HalfOf(color.g) << 16, HalfOf(color.b) | HalfOf(color.a) << 16};
}

} // namespace

Result<void> FlatPainter::Create(nvrhi::IDevice* device)
{
	m_Vertex = MakeShader(device, nvrhi::ShaderType::Vertex, {"SpriteVertex", s_SpriteSpriteVertex});
	m_Pixel = MakeShader(device, nvrhi::ShaderType::Pixel, {"SpritePixel", s_SpriteSpritePixel});
	m_Mask = MakeShader(device, nvrhi::ShaderType::Pixel, {"SpriteMaskPixel", s_SpriteSpriteMaskPixel});
	m_Layout = device->createBindingLayout(nvrhi::BindingLayoutDesc()
			.setVisibility(nvrhi::ShaderType::AllGraphics)
			.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(21))
			.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(22))
			.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(23)));
	if (!m_Vertex || !m_Pixel || !m_Mask || !m_Layout)
		return Error{"the shaders for sprites were refused"};
	return {};
}

nvrhi::IBindingSet* FlatPainter::Resources(nvrhi::IDevice* device, const RenderAssets& assets)
{
	return m_Set.Get(device, m_Layout,
		nvrhi::BindingSetDesc()
			.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(21, m_Sprites.Get()))
			.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(22, assets.Frames()))
			.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(23, m_Tiles.Get())));
}

void FlatPainter::Gather(const RenderScene& scene, const std::unordered_map<Entity, uint8_t>& outlined,
	RenderAssets& assets, const RenderCamera& camera, float aspect)
{
	m_Seen.clear();
	m_Places.clear();
	m_Orders.clear();
	m_TileNumbers.clear();
	m_SpriteCount = 0;
	m_Farthest = 0;
	m_IsFlatScene = true;
	m_LastSheets.fill({});
	Eye eye{camera.Position, camera.Rotation * vec3(0, 0, -1),
		SidesOf(ProjectionMatrix(camera.Lens, aspect, camera.Lens.Near + 1) * ViewMatrix(camera))};
	eye.Sees.Add(vec4(eye.Forward, -glm::dot(eye.Forward, eye.Position)));
	for (const RenderFlat& flat : scene.Flats)
	{
		uint32_t flags = 0;
		if (!outlined.empty())
			if (const auto found = outlined.find(flat.Source); found != outlined.end())
				flags = uint32_t(found->second) << Shaders::SpriteOutlineShift;
		if (flat.Sprite)
			AddSprite(flat, flags, assets, eye);
		else
			AddMap(flat, flags, assets, eye);
	}
}

bool FlatPainter::IsSeen(const FlatQuad& quad, const Eye& eye)
{
	const vec3 middle = quad.Corner + (quad.Right + quad.Up) * 0.5f;
	// Of a ball around it, also if its corners are not square.
	const float radius = std::sqrt((glm::dot(quad.Right, quad.Right) + glm::dot(quad.Up, quad.Up)) * 0.5f);
	if (!(glm::dot(middle, middle) + radius <= std::numeric_limits<float>::max()))
		return false;
	m_IsFlatScene &= IsFlat(quad);
	m_Farthest = std::max(m_Farthest, glm::dot(middle - eye.Position, eye.Forward) + radius);
	for (int i = 0; i < eye.Sees.Count; i++)
	{
		const vec4& plane = eye.Sees.Planes[static_cast<size_t>(i)];
		if (plane.x * middle.x + plane.y * middle.y + plane.z * middle.z + plane.w < -radius)
			return false;
	}
	return true;
}

const SheetOnCard& FlatPainter::GetSheet(AssetId id, RenderAssets& assets)
{
	auto& [lastId, sheet] = m_LastSheets[id.Value % m_LastSheets.size()];
	if (!sheet || lastId != id)
	{
		sheet = &assets.GetSheet(id);
		lastId = id;
	}
	return *sheet;
}

void FlatPainter::AddSprite(const RenderFlat& flat, uint32_t flags, RenderAssets& assets, const Eye& eye)
{
	const SpriteRenderer& sprite = *flat.Sprite;
	const SheetOnCard& sheet = GetSheet(sprite.Texture, assets);
	const auto number = static_cast<size_t>(sprite.Frame);
	RenderAssets::FrameOnCard missing;
	const FrameShape* shape = number < sheet.Frames.size() ? &sheet.Frames[number] : nullptr;
	uint32_t frame = sheet.FirstFrame + static_cast<uint32_t>(number);
	if (!shape || shape->Pixels.x <= 0)
	{
		missing = assets.GetFrame(sprite.Texture, sheet, sprite.Frame);
		shape = &missing.Shape;
		frame = missing.Index;
	}
	const FlatQuad quad = QuadOf(sprite, *shape, flat.WorldFromLocal);
	if (!IsSeen(quad, eye))
		return;
	vec2 extent(0);
	if (sprite.Fill != SpriteFill::Stretched && !sheet.IsPlain)
	{
		flags |= sprite.Fill == SpriteFill::Tiled ? Shaders::SpriteIsTiled : Shaders::SpriteIsSliced;
		extent = vec2(sprite.Size.x > 0 ? sprite.Size.x * sheet.PixelsPerMetre : shape->Pixels.x,
			sprite.Size.y > 0 ? sprite.Size.y * sheet.PixelsPerMetre : shape->Pixels.y);
	}
	flags |= (sprite.IsLit ? Shaders::SpriteIsLit : 0u) | (sprite.AddsLight ? Shaders::SpriteAddsLight : 0u);
	m_Seen.push_back(
		{quad.Corner, frame, quad.Right, flags, quad.Up, 0, PackColor(sprite.Color), std::bit_cast<uvec2>(extent)});
	m_Places.push_back({vec3(flat.WorldFromLocal[3]), sprite.Layer, sprite.SortsByHeight});
	m_Orders.push_back(flat.Order);
	m_SpriteCount++;
}

void FlatPainter::AddMap(const RenderFlat& flat, uint32_t flags, RenderAssets& assets, const Eye& eye)
{
	const TileMap& map = *flat.Map;
	const SheetOnCard& sheet = GetSheet(map.Texture, assets);
	const vec2 size = CellSizeOf(map, sheet.Frames.empty() ? FrameShape() : sheet.Frames[0]);
	const FlatQuad cell{
		vec3(flat.WorldFromLocal[3]), vec3(flat.WorldFromLocal[0]) * size.x, vec3(flat.WorldFromLocal[1]) * size.y};
	flags |= Shaders::SpriteIsTiles | (map.IsLit ? Shaders::SpriteIsLit : 0u);
	std::vector<std::pair<uint32_t, uint32_t>> moving; // Which frame is shown now in place of which.
	for (const SpriteClip& clip : sheet.MovingTiles)
		moving.push_back({static_cast<uint32_t>(clip.Frames[0]), static_cast<uint32_t>(clip.FrameAt(map.Seconds))});
	const auto count = static_cast<uint32_t>(sheet.Frames.size());

	for (const TileChunk& chunk : map.Chunks)
	{
		constexpr float Size = TileChunk::Size;
		const FlatQuad square{cell.Corner + cell.Right * (static_cast<float>(chunk.X) * Size) +
								  cell.Up * (static_cast<float>(chunk.Y) * Size),
			cell.Right * Size, cell.Up * Size};
		if (!IsSeen(square, eye))
			continue;
		const size_t first = m_TileNumbers.size();
		m_TileNumbers.resize(first + chunk.Tiles.size());
		const std::span<uint32_t> tiles = std::span(m_TileNumbers).subspan(first);
		bool isMissing = false;
		for (size_t i = 0; i < tiles.size(); i++)
		{
			const auto tile = static_cast<uint32_t>(chunk.Tiles[i]);
			const uint32_t frame = tile & Shaders::TileFrame;
			tiles[i] = tile == Shaders::NoTile ? tile
					   : sheet.IsPlain         ? tile & ~Shaders::TileFrame
					   : frame < count         ? tile
											   : Shaders::MissingTile;
			isMissing |= tiles[i] == Shaders::MissingTile;
		}
		if (isMissing) // Says so, once.
			(void)assets.GetFrame(map.Texture, sheet, static_cast<int>(count));
		if (!moving.empty())
			for (uint32_t& tile : tiles)
				for (const auto& [from, now] : moving)
					if (tile < Shaders::MissingTile && (tile & Shaders::TileFrame) == from)
					{
						tile = (tile & ~Shaders::TileFrame) | now;
						break;
					}
		m_Seen.push_back({cell.Corner, sheet.FirstFrame, cell.Right, flags, cell.Up, static_cast<uint32_t>(first),
			PackColor(map.Color), std::bit_cast<uvec2>(ivec2(chunk.X, chunk.Y) * TileChunk::Size)});
		m_Places.push_back({vec3(flat.WorldFromLocal[3]), map.Layer, false});
		m_Orders.push_back(flat.Order);
	}
}

// Mostly there is nothing else that can be seen through: then a flat thing's rank is its number.
void FlatPainter::Rank(std::span<const Other> others)
{
	m_Ranked.clear();
	size_t other = 0;
	for (size_t i = 0; i < m_Seen.size() && !others.empty(); i++)
	{
		for (; other < others.size() && others[other].Order < m_Orders[i]; other++)
			m_Ranked.push_back(-1 - static_cast<int>(other));
		m_Ranked.push_back(static_cast<int>(i));
	}
	for (; other < others.size(); other++)
		m_Ranked.push_back(-1 - static_cast<int>(other));
}

void FlatPainter::Arrange(const RenderCamera& eye, std::span<const Other> others)
{
	m_Runs.clear();
	m_Outlined.clear();
	Rank(others);
	const vec3 up = eye.Rotation * vec3(0, 1, 0);
	const vec3 axis = DepthAxis(eye.Rotation * vec3(0, 0, -1), m_IsFlatScene && others.empty());
	const size_t count = others.empty() ? m_Seen.size() : m_Ranked.size();
	m_Keys.resize(count);
	for (size_t rank = 0; rank < count; rank++)
	{
		const int which = others.empty() ? static_cast<int>(rank) : m_Ranked[rank];
		const Other* const other = which < 0 ? &others[static_cast<size_t>(-1 - which)] : nullptr;
		const Place place = other ? Place{other->Center, other->Layer} : m_Places[size_t(which)];
		m_Keys[rank] = KeyOf({.Layer = place.Layer,
			.Depth = glm::dot(place.At - eye.Position, axis),
			.Height = glm::dot(place.At - eye.Position, up),
			.SortsByHeight = place.SortsByHeight,
			.Rank = static_cast<uint32_t>(rank)});
	}
	SortKeys(m_Keys, m_SpareKeys);

	m_Records.resize(m_Seen.size());
	uint32_t at = 0;
	for (const CoverKey& key : m_Keys)
	{
		const int which = others.empty() ? static_cast<int>(key.Rank()) : m_Ranked[key.Rank()];
		if (which < 0)
		{
			m_Runs.push_back({.Other = -1 - which});
			continue;
		}
		const Shaders::SpriteData& record = m_Records[at] = m_Seen[static_cast<size_t>(which)];
		if (m_Runs.empty() || m_Runs.back().Other >= 0)
			m_Runs.push_back({-1, at, 0});
		m_Runs.back().Count++;
		if (record.Flags >> Shaders::SpriteOutlineShift)
		{
			if (m_Outlined.empty() || m_Outlined.back().First + m_Outlined.back().Count != at)
				m_Outlined.push_back({-1, at, 0});
			m_Outlined.back().Count++;
		}
		at++;
	}
}

void FlatPainter::Write(nvrhi::IDevice* device, nvrhi::ICommandList* commands)
{
	m_Sprites.Write(device, commands, m_Records.data(), m_Records.size());
	m_Tiles.Write(device, commands, m_TileNumbers.data(), m_TileNumbers.size());
}

} // namespace Engine
