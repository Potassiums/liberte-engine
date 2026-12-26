#include "Editor/GameInterface/InterfaceMap.h"

#include <algorithm>

namespace Engine::Editor
{

InterfaceMap::InterfaceMap(const World& world, TextBook& texts, std::optional<vec2> shape)
	: m_World(&world)
{
	for (const Entity top : InterfaceTops(world))
	{
		const Screen* screen = world.TryGet<Screen>(top);
		const vec2 own = glm::max(screen ? screen->Size : Screen::UsualSize, vec2(1));
		Sheet sheet{.Top = top, .Room = own};
		if (shape && shape->x > 0 && shape->y > 0)
			sheet.Room = *shape / std::min(shape->x / own.x, shape->y / own.y);
		sheet.Layout = LayOut(world, texts, sheet.Room, {.Only = top});
		for (size_t i = 0; i < sheet.Layout.Boxes.size(); i++)
			m_Places[sheet.Layout.Boxes[i].Source] = {uint32_t(m_Sheets.size()), uint32_t(i)};
		m_Sheets.push_back(std::move(sheet));
	}
}

const BoxPlace* InterfaceMap::Find(Entity box) const
{
	const auto found = m_Places.find(box);
	return found == m_Places.end() ? nullptr : &m_Sheets[found->second.first].Layout.Boxes[found->second.second];
}

BoxRoom InterfaceMap::RoomIn(Entity parent) const
{
	bool isRight = true; // It lies right in what is found, with nothing in between.
	for (Entity at = parent; at != Entity::None; at = m_World->ParentOf(at), isRight = false)
	{
		if (const BoxPlace* box = Find(at))
			return {m_Sheets[m_Places.at(at).first].Top, box->Place, box->Size, isRight && m_World->Has<Stack>(at)};
		for (const Sheet& sheet : m_Sheets)
			if (sheet.Top == at)
				return {at, {}, sheet.Room, false};
	}
	return {Entity::None, {}, Screen::UsualSize, false};
}

BoxRoom InterfaceMap::RoomOf(Entity box) const
{
	return RoomIn(m_World->ParentOf(box));
}

std::optional<BoxSpot> InterfaceMap::SpotOf(Entity box) const
{
	const BoxPlace* place = Find(box);
	if (!place)
		return {};
	return BoxSpot{RoomOf(box).Place(place->Low), place->Size};
}

Box InterfaceMap::PutTo(Entity entity, const BoxSpot& spot) const
{
	Box box = *m_World->TryGet<Box>(entity);
	const BoxRoom room = RoomOf(entity);
	if (room.IsStack)
	{
		if (!FitsWidth(box.Fits))
			box.Size.x = spot.Size.x;
		if (!FitsHeight(box.Fits))
			box.Size.y = spot.Size.y;
		return box;
	}
	const std::optional<FlatPlace> back = room.Place.Inverse();
	return back ? Placed(box, room.Size, (*back)(spot.Low), spot.Size) : box;
}

BoxAnchor AnchorFor(vec2 room, vec2 low, vec2 size)
{
	AnchorSides sides;
	const vec2 share = size / glm::max(room, vec2(1)), middle = (low + size * 0.5f) / glm::max(room, vec2(1));
	const auto third = [](float at) { return at < 1 / 3.0f ? 0.0f : at > 2 / 3.0f ? 1.0f : 0.5f; };
	sides.IsStretchedX = share.x >= 0.9f;
	sides.IsStretchedY = share.y >= 0.9f;
	sides.At = {third(middle.x), third(middle.y)};
	return AnchorOf(sides);
}

} // namespace Engine::Editor
