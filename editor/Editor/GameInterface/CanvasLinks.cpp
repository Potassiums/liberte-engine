#include "Editor/GameInterface/CanvasLinks.h"

#include "Editor/GameInterface/BoxTools.h"

#include <algorithm>

namespace Engine::Editor
{

std::vector<Entity> CanvasesOf(const World& world)
{
	std::vector<Entity> found;
	for (const World::OutlineEntry& entry : world.Outline())
		if (world.Has<Canvas>(entry.At))
			found.push_back(entry.At);
	return found;
}

Entity CanvasAround(const World& world, Entity entity)
{
	while (entity != Entity::None && !world.Has<Canvas>(entity))
		entity = world.ParentOf(entity);
	return entity;
}

Entity ClickedAt(const World& world, Entity box)
{
	for (Entity at = box; at != Entity::None && !world.Has<Canvas>(at); at = world.ParentOf(at))
		if (world.Has<Button>(at))
			return at;
	const Entity parent = world.ParentOf(box);
	const bool isWritten =
		parent != Entity::None && world.Has<Box>(parent) && LabelOf(world, parent) == world.IdOf(box);
	return isWritten ? parent : box; // Nobody clicks on the letters only.
}

std::vector<Entity> ButtonsOn(const World& world, Entity canvas)
{
	std::vector<Entity> found;
	for (const Entity entity : world.InOrder(canvas))
		if (world.Has<Button>(entity) && world.Has<Box>(entity))
			found.push_back(entity);
	return found;
}

std::optional<size_t> LinkBy(const World& world, Entity canvas, Entity item)
{
	const Canvas* from = canvas == Entity::None ? nullptr : world.TryGet<Canvas>(canvas);
	if (!from || item == Entity::None)
		return {};
	for (size_t i = 0; i < from->Links.size(); i++)
		if (from->Links[i].By == world.IdOf(item) && world.Find(from->Links[i].To) != Entity::None)
			return i;
	return {};
}

std::string WordsOn(const World& world, Entity item)
{
	constexpr size_t Most = 24; // Letters.
	const Entity label = world.Find(LabelOf(world, item));
	std::string words = label == Entity::None ? "" : world.TryGet<Label>(label)->Text;
	words = words.substr(0, words.find('\n'));
	if (words.empty())
		return world.NameOf(item);
	const auto begins = [](char letter) { return (letter & 0xC0) != 0x80; }; // And does not go on with one of UTF-8.
	size_t letters = 0;
	for (size_t i = 0; i < words.size(); i++)
		if (begins(words[i]) && ++letters > Most)
			return words.substr(0, i) + "...";
	return words;
}

bool LeadsTo(const World& world, Entity from, Entity to)
{
	std::vector<Entity> open{from};
	for (size_t i = 0; i < open.size(); i++)
	{
		if (open[i] == to)
			return true;
		if (const Canvas* canvas = world.TryGet<Canvas>(open[i]))
			for (const CanvasLink& link : canvas->Links)
				if (const Entity next = world.Find(link.To);
					next != Entity::None && std::ranges::find(open, next) == open.end())
					open.push_back(next);
	}
	return false;
}

bool WaitsFor(const Canvas& opened, const Canvas& from)
{
	if (!SaysHowItBehaves(opened.Purpose) || !SaysHowItBehaves(from.Purpose))
		return opened.Purpose != CanvasPurpose::StartScreen; // Nothing comes before that.
	const CanvasUse use = UsualFor(opened.Purpose), before = UsualFor(from.Purpose);
	return !use.IsShown || (before.IsShown && before.Layer >= use.Layer); // Those of the beginning cover what follows.
}

bool WaitsForLink(const World& world, Entity canvas)
{
	const Canvas& opened = *world.TryGet<Canvas>(canvas);
	const EntityId id = world.IdOf(canvas);
	return std::ranges::any_of(CanvasesOf(world),
		[&](Entity other)
		{
			const Canvas& from = *world.TryGet<Canvas>(other);
			return other != canvas && WaitsFor(opened, from) &&
				   std::ranges::any_of(from.Links, [&](const CanvasLink& link) { return link.To == id; });
		});
}

} // namespace Engine::Editor
