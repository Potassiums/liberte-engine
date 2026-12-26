#include "Editor/GameInterface/BoxTools.h"

#include <algorithm>
#include <cmath>

namespace Engine::Editor
{

namespace
{

bool Contains(std::span<const Entity> entities, Entity entity)
{
	return std::ranges::find(entities, entity) != entities.end();
}

bool HasSomethingToSee(const BoxPlace& box)
{
	const Picture* fill = box.Fill;
	return box.Writing || (fill && ((fill->IsFilled && fill->Color.a > 0) || fill->Border > 0 || fill->Shadow > 0 ||
									   fill->InnerShadow > 0));
}

// There is nothing to see, but it reaches over the whole Canvas, where it would be in the way of everything.
bool IsVeil(const InterfaceMap::Sheet& sheet, const BoxPlace& box)
{
	if (HasSomethingToSee(box))
		return false;
	const vec2 across = glm::abs(box.Place.X * box.Size.x), down = glm::abs(box.Place.Y * box.Size.y);
	return across.x + down.x >= sheet.Room.x * 0.95f && across.y + down.y >= sheet.Room.y * 0.95f;
}

} // namespace

bool IsHiddenForWork(const World& world, const std::unordered_set<EntityId>& hidden, Entity entity)
{
	for (; entity != Entity::None && !hidden.empty(); entity = world.ParentOf(entity))
		if (hidden.contains(world.IdOf(entity)))
			return true;
	return false;
}

void ShowForWork(InterfaceLayout& layout, const World& world, const std::unordered_set<EntityId>& hidden,
	std::span<const Entity> selected)
{
	for (BoxPlace& box : layout.Boxes) // Those that hold others come first.
	{
		const bool isWanted = std::ranges::any_of(
			selected, [&](Entity entity) { return entity == box.Source || world.IsInside(entity, box.Source); });
		box.IsShown = (box.Component->IsShown || isWanted) && !IsHiddenForWork(world, hidden, box.Source) &&
					  (box.Parent < 0 || layout.Boxes[static_cast<size_t>(box.Parent)].IsShown);
	}
}

EntityId LabelOf(const World& world, Entity box)
{
	if (world.Has<Label>(box))
		return world.IdOf(box);
	const std::vector<Entity>& children = world.ChildrenOf(box);
	for (const Entity child : children)
		if (world.Has<Label>(child))
			return world.Has<Button>(box) || children.size() == 1 ? world.IdOf(child) : EntityId();
	return {};
}

std::vector<Entity> BoxesAt(const InterfaceMap::Sheet& sheet, vec2 point)
{
	const std::vector<BoxPlace>& boxes = sheet.Layout.Boxes;
	const BoxPlace* top = sheet.Layout.At(point, [&](const BoxPlace& box) { return !IsVeil(sheet, box); });
	std::vector<Entity> found;
	for (; top; top = top->Parent < 0 ? nullptr : &boxes[static_cast<size_t>(top->Parent)])
		found.push_back(top->Source);
	std::ranges::reverse(found);
	return found;
}

Entity TakenOf(const World& world, std::span<const Entity> boxes, std::span<const Entity> selected)
{
	Entity taken = Entity::None;
	for (const Entity box : boxes)
	{
		const bool isOpen = taken == Entity::None || std::ranges::any_of(selected, [&](Entity one)
														 { return world.IsInside(one, taken) && one != taken; });
		if (!isOpen)
			break;
		taken = box;
	}
	return taken;
}

Entity HolderAt(
	const World& world, const InterfaceMap::Sheet& sheet, vec2 point, std::span<const Entity> picked, bool areMoved)
{
	const BoxPlace* holder = sheet.Layout.At(point,
		[&](const BoxPlace& box)
		{
			// A text holds nothing, and neither does what is seen in part only: that is the inside of a bar.
			if (box.Writing || (box.Fill && box.Fill->Part < 1))
				return false;
			if (areMoved && std::ranges::any_of(picked, [&](Entity one) { return world.IsInside(box.Source, one); }))
				return false;
			return !IsVeil(sheet, box) ||
				   std::ranges::any_of(picked, [&](Entity one) { return world.IsInside(one, box.Source); });
		});
	return holder ? holder->Source : Entity::None;
}

Entity OutOfStack(const World& world, const InterfaceMap& map, Entity holder, vec2 point, std::span<const Entity> moved)
{
	Entity found = holder;
	for (Entity at = holder; at != Entity::None && map.Find(at); at = world.ParentOf(at))
	{
		const Entity parent = world.ParentOf(at);
		const Stack* stack = parent == Entity::None ? nullptr : world.TryGet<Stack>(parent);
		if (!stack || !map.Find(parent))
			continue;
		const BoxPlace& box = *map.Find(at);
		const std::optional<FlatPlace> back = box.Place.Inverse();
		const int axis = stack->Direction == StackDirection::Row ? 0 : 1;
		const float share = back ? (*back)(point)[axis] / std::max(box.Size[axis], 1.0f) : 0.5f;
		if (std::ranges::any_of(moved, [&](Entity one) { return world.ParentOf(one) == parent; }) || share < 0.25f ||
			share > 0.75f)
			found = parent;
	}
	return found;
}

// --- sizes ---

PulledBox PulledFrom(const World& world, const InterfaceMap& map, Entity box)
{
	return {*map.SpotOf(box), map.RoomOf(box).Place, map.Find(box)->Place, world.TryGet<Box>(box)->Pivot};
}

BoxSpot PulledFrame(const BoxSpot& around, const BoxPull& pull)
{
	const vec2 side(pull.Side);
	vec2 size = glm::max(around.Size + side * pull.By * (pull.IsFromMiddle ? 2.0f : 1.0f), vec2(1));
	if (pull.KeepsShape && std::min(around.Size.x, around.Size.y) > 0)
	{
		const vec2 times = size / around.Size;
		// By the direction in which it was pulled further.
		const float by = pull.Side.y == 0                                ? times.x
						 : pull.Side.x == 0                              ? times.y
						 : std::abs(times.x - 1) > std::abs(times.y - 1) ? times.x
																		 : times.y;
		size = glm::max(around.Size * by, vec2(1));
	}
	if (pull.IsWhole)
		size = glm::max(glm::round(size), vec2(1));
	const vec2 fixed = pull.IsFromMiddle ? vec2(0.5f) : (vec2(1) - side) / 2.0f;
	return {around.Low + fixed * (around.Size - size), size};
}

BoxSpot Pulled(const PulledBox& box, const BoxPull& pull)
{
	const std::optional<FlatPlace> toOwn = box.Own.Inverse(), toRoom = box.Room.Inverse();
	if (!toOwn || !toRoom)
		return box.Spot;
	BoxPull own = pull;
	own.By = toOwn->Turned(pull.By);
	const vec2 before = box.Spot.Size, size = PulledFrame({vec2(0), before}, own).Size;
	// What is not pulled stays on the same spot of the Canvas, however the Box is turned around its pivot.
	const vec2 fixed = pull.IsFromMiddle ? vec2(0.5f) : (vec2(1) - vec2(pull.Side)) / 2.0f;
	const vec2 still = (*toRoom)(box.Own(fixed * before));
	const vec2 low = still - box.Pivot * size - toRoom->Turned(box.Own.Turned((fixed - box.Pivot) * size));
	return {box.Room(low), size};
}

BoxSpot Pulled(const BoxSpot& spot, const BoxSpot& around, const BoxSpot& now)
{
	const vec2 times = now.Size / glm::max(around.Size, vec2(1e-3f));
	return {now.Low + (spot.Low - around.Low) * times, spot.Size * times};
}

// --- lines ---

vec2 BoxGuides::Snap(const BoxSpot& box, ivec2 side, float reach) const
{
	vec2 by(0);
	for (int axis = 0; axis < 2; axis++)
	{
		if (side != ivec2(0) && side[axis] == 0)
			continue;
		float closest = reach;
		for (const float own : {0.0f, 0.5f, 1.0f})
		{
			if (side[axis] != 0 && own != float(side[axis] + 1) / 2)
				continue;
			const float at = box.Low[axis] + box.Size[axis] * own;
			for (const BoxSpot& other : m_Boxes)
				for (const float share : {0.0f, 0.5f, 1.0f})
					if (const float to = other.Low[axis] + other.Size[axis] * share - at; std::abs(to) < closest)
					{
						closest = std::abs(to);
						by[axis] = to;
					}
		}
		if (m_Grid > 0 && closest >= reach) // Nothing else is near.
		{
			const float at = box.Low[axis] + (side[axis] > 0 ? box.Size[axis] : 0);
			by[axis] = std::round(at / m_Grid) * m_Grid - at;
		}
	}
	return by;
}

std::vector<BoxGuide> BoxGuides::Touched(const BoxSpot& box, ivec2 side) const
{
	std::vector<BoxGuide> lines;
	for (int axis = 0; axis < 2; axis++)
	{
		if (side != ivec2(0) && side[axis] == 0)
			continue;
		const int across = 1 - axis;
		for (const float own : {0.0f, 0.5f, 1.0f})
		{
			if (side[axis] != 0 && own != float(side[axis] + 1) / 2)
				continue;
			BoxGuide line{
				axis, box.Low[axis] + box.Size[axis] * own, box.Low[across], box.Low[across] + box.Size[across]};
			bool isTouched = false;
			for (const BoxSpot& other : m_Boxes)
				for (const float share : {0.0f, 0.5f, 1.0f})
					if (std::abs(other.Low[axis] + other.Size[axis] * share - line.At) < 0.02f)
					{
						isTouched = true;
						line.From = std::min(line.From, other.Low[across]);
						line.To = std::max(line.To, other.Low[across] + other.Size[across]);
					}
			if (isTouched)
				lines.push_back(line);
		}
	}
	return lines;
}

// --- rows and columns ---

StackSlot SlotIn(const World& world, const InterfaceMap& map, Entity entity, vec2 point, std::span<const Entity> moved)
{
	const Stack& stack = *world.TryGet<Stack>(entity);
	const BoxPlace& own = *map.Find(entity);
	const int along = stack.Direction == StackDirection::Row ? 0 : 1, across = 1 - along;
	const std::optional<FlatPlace> back = own.Place.Inverse();
	const vec2 at = back ? (*back)(point) : vec2(0);

	StackSlot slot;
	const BoxPlace* before = nullptr; // Those between which it goes.
	const BoxPlace* after = nullptr;
	int count = 0;
	for (const Entity child : world.ChildrenOf(entity))
	{
		if (Contains(moved, child))
			continue;
		if (const BoxPlace* box = map.Find(child); box && box->IsShown && !after)
		{
			const vec2 middle = box->Low + box->Size / 2.0f, high = box->Low + box->Size;
			const bool isLater = stack.PerLine > 0 && at[across] > high[across] + stack.Gap / 2,
					   isEarlier = stack.PerLine > 0 && at[across] < box->Low[across] - stack.Gap / 2;
			if (isEarlier || (!isLater && at[along] < middle[along]))
			{
				after = box;
				slot.Index = count;
			}
			else
				before = box;
		}
		count++;
	}
	if (!after)
		slot.Index = count;

	// In a grid the line is where it would stand first in its line, or last in the one before.
	const bool isBefore = after && (!before || std::abs(before->Low[across] - after->Low[across]) < 1);
	vec2 from(0), to(0);
	const BoxPlace* beside = isBefore ? after : before;
	from[across] = beside ? beside->Low[across] : stack.Padding[across];
	to[across] = beside ? beside->Low[across] + beside->Size[across] : own.Size[across] - stack.Padding[across];
	from[along] = to[along] = isBefore && before ? (before->Low[along] + before->Size[along] + after->Low[along]) / 2
							  : isBefore         ? after->Low[along] - stack.Gap / 2
							  : before           ? before->Low[along] + before->Size[along] + stack.Gap / 2
												 : stack.Padding[along];
	slot.From = own.Place(from);
	slot.To = own.Place(to);
	return slot;
}

} // namespace Engine::Editor
