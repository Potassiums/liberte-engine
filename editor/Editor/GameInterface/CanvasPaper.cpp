#include "Editor/GameInterface/CanvasPaper.h"

#include "Engine/Interface/InterfaceLayout.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace Engine::Editor
{

namespace
{

// A group that holds only Canvases is as good as a folder: that is how they were kept together before there were any.
bool IsPlainGroup(const World& world, Entity entity)
{
	return world.ComponentsOf(entity).empty() && !world.LinkOf(entity);
}

bool IsApart(const CanvasSpot& one, const CanvasSpot& other, float gap)
{
	return one.Corner.x >= other.Corner.x + other.Size.x + gap || other.Corner.x >= one.Corner.x + one.Size.x + gap ||
		   one.Corner.y >= other.Corner.y + other.Size.y + gap || other.Corner.y >= one.Corner.y + one.Size.y + gap;
}

} // namespace

InterfaceParts::InterfaceParts(const World& world)
	: m_World(world)
{
	const World::Lookup<Canvas> canvases(world);
	const World::Lookup<CanvasFolder> folders(world);
	const World::Lookup<Box> boxes(world);
	const auto addAll = [&](const auto& self, Entity entity) -> void
	{
		m_All.insert(entity);
		if (folders.TryGet(entity))
			m_Folders.insert(entity);
		if (canvases.TryGet(entity))
			m_Canvases++;
		for (const Entity child : world.ChildrenOf(entity))
			self(self, child);
	};
	// Whether it belongs here with all that is below it. If not, those of its children that do begin on their own.
	const auto look = [&](const auto& self, Entity entity) -> bool
	{
		if (canvases.TryGet(entity) || folders.TryGet(entity) || boxes.TryGet(entity))
		{
			addAll(addAll, entity);
			return true;
		}
		const std::vector<Entity>& children = world.ChildrenOf(entity);
		std::vector<Entity> inside;
		bool holdsCanvas = false;
		for (const Entity child : children)
			if (self(self, child))
			{
				inside.push_back(child);
				holdsCanvas |= canvases.TryGet(child) || m_Folders.contains(child);
			}
		if (holdsCanvas && inside.size() == children.size() && IsPlainGroup(world, entity))
		{
			m_All.insert(entity);
			m_Folders.insert(entity);
			return true;
		}
		m_Tops.insert(m_Tops.end(), inside.begin(), inside.end());
		return false;
	};
	if (!world.HasAny<Canvas>() && !world.HasAny<CanvasFolder>() && !world.HasAny<Box>())
		return;
	for (const Entity root : world.ChildrenOf(Entity::None))
		if (look(look, root))
			m_Tops.push_back(root);
}

Entity InterfaceParts::FolderOf(Entity entity) const
{
	const Entity parent = m_World.ParentOf(entity);
	return IsFolder(parent) ? parent : Entity::None;
}

float GapFor(vec2 size)
{
	return std::max(std::round(std::max(size.x, size.y) * 0.06f), 16.0f);
}

std::vector<CanvasSpot> SpotsOnPaper(const World& world)
{
	const std::vector<Entity> tops = InterfaceTops(world);
	const std::unordered_set<Entity> known(tops.begin(), tops.end());
	const InterfaceParts parts(world);
	std::vector<CanvasSpot> spots;
	for (const World::OutlineEntry& entry : world.Outline())
	{
		if (!known.contains(entry.At))
			continue;
		const Canvas* canvas = world.TryGet<Canvas>(entry.At);
		CanvasSpot spot{.Top = entry.At, .Size = glm::max(canvas ? canvas->Size : Canvas::UsualSize, vec2(1))};
		if (canvas && canvas->IsPlaced)
		{
			spot.Corner = canvas->Place;
			spot.IsPlaced = std::ranges::none_of(
				spots, [&](const CanvasSpot& other) { return other.IsPlaced && other.Corner == spot.Corner; });
		}
		spots.push_back(spot);
	}
	vec2 at(0);
	bool isFirst = true;
	for (const CanvasSpot& spot : spots)
		if (spot.IsPlaced)
		{
			at.x = isFirst ? spot.Corner.x + spot.Size.x + GapFor(spot.Size)
						   : std::max(at.x, spot.Corner.x + spot.Size.x + GapFor(spot.Size));
			at.y = isFirst ? spot.Corner.y : std::min(at.y, spot.Corner.y);
			isFirst = false;
		}
	Entity folder = Entity::None;
	for (CanvasSpot& spot : spots)
	{
		if (spot.IsPlaced)
			continue;
		const Entity own = parts.FolderOf(spot.Top);
		if (std::exchange(folder, own) != own && !isFirst) // Their frames need room between them.
			at.x += GapFor(spot.Size);
		isFirst = false;
		spot.Corner = at;
		at.x += spot.Size.x + GapFor(spot.Size);
	}
	return spots;
}

vec2 FreeSpot(const World& world, vec2 size, Entity folder)
{
	const std::vector<CanvasSpot> all = SpotsOnPaper(world);
	const float gap = GapFor(size);
	const auto beside = [&](const auto& counts) -> std::optional<vec2>
	{
		std::optional<vec2> at;
		for (const CanvasSpot& spot : all)
			if (counts(spot))
			{
				const vec2 right(spot.Corner.x + spot.Size.x + std::max(gap, GapFor(spot.Size)), spot.Corner.y);
				at = at ? vec2(std::max(at->x, right.x), std::min(at->y, right.y)) : right;
			}
		return at;
	};
	std::optional<vec2> at;
	if (folder != Entity::None)
		at = beside([&](const CanvasSpot& spot) { return world.IsInside(spot.Top, folder); });
	if (!at)
		at = beside([](const CanvasSpot&) { return true; });
	CanvasSpot spot{.Corner = at.value_or(vec2(0)), .Size = size};
	// Past whatever lies there already.
	for (bool isFree = false; !isFree;)
	{
		isFree = true;
		for (const CanvasSpot& other : all)
			if (!IsApart(spot, other, gap / 2))
			{
				spot.Corner.x = other.Corner.x + other.Size.x + gap;
				isFree = false;
			}
	}
	return spot.Corner;
}

} // namespace Engine::Editor
