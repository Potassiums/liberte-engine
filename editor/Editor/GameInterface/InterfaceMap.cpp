#include "Editor/GameInterface/InterfaceMap.h"

#include "Editor/GameInterface/CanvasPaper.h"

#include <algorithm>

namespace Engine::Editor
{

InterfaceMap::InterfaceMap(const World& world, TextBook& texts, std::optional<vec2> shape)
	: m_World(&world)
{
	const std::vector<CanvasSpot> spots = SpotsOnPaper(world);
	for (const Entity top : InterfaceTops(world))
	{
		const CanvasSpot& spot = *std::ranges::find(spots, top, &CanvasSpot::Top);
		const vec2 own = spot.Size;
		Sheet sheet{.Top = top, .Corner = spot.Corner, .Room = own};
		if (shape && shape->x > 0 && shape->y > 0)
			sheet.Room = *shape / std::min(shape->x / own.x, shape->y / own.y);
		m_Stretch = glm::max(m_Stretch, sheet.Room / own);
		sheet.Layout = LayOut(world, texts, sheet.Room, {.Only = top});
		m_Sheets.push_back(std::move(sheet));
	}
	for (Sheet& sheet : m_Sheets)
		sheet.Corner *= m_Stretch;
	NotePlaces();
}

void InterfaceMap::NotePlaces()
{
	m_Places.clear();
	for (size_t i = 0; i < m_Sheets.size(); i++)
		for (size_t j = 0; j < m_Sheets[i].Layout.Boxes.size(); j++)
			m_Places[m_Sheets[i].Layout.Boxes[j].Source] = {uint32_t(i), uint32_t(j)};
}

void InterfaceMap::LeaveOut(const std::function<bool(Entity)>& isHidden)
{
	if (std::erase_if(m_Sheets, [&](const Sheet& sheet) { return isHidden(sheet.Top); }) > 0)
		NotePlaces();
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
	return {Entity::None, {}, Canvas::UsualSize, false};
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
