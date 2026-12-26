#pragma once
// Where everything in the interfaces of a scene lies while they are edited: each Canvas is laid out at its own Size, so
// that a pixel is one of its units. The commands ask this, and so does the window's paper.
#include "Engine/Interface/InterfaceLayout.h"

#include <functional>

namespace Engine::Editor
{

struct BoxRoom // What a Box lies in: another one, or a Canvas.
{
	Entity Top = Entity::None; // The Canvas, or the Box without one with which it begins.
	FlatPlace Place;           // From its units to those of the Canvas.
	vec2 Size{0.0f};
	bool IsStack = false; // It puts what lies right in it where it likes.
};

struct BoxSpot // Where a Box lies, whatever it holds on to.
{
	vec2 Low{0.0f}; // In units of the Canvas, before it is turned.
	vec2 Size{0.0f};
};

class InterfaceMap
{
public:
	// `shape`: as it looks on a screen of these pixels instead, of which only the shape counts.
	InterfaceMap(const World& world, TextBook& texts, std::optional<vec2> shape = {});

	struct Sheet
	{
		Entity Top = Entity::None;
		vec2 Corner{0.0f}; // On the paper.
		vec2 Room{0.0f};
		InterfaceLayout Layout;
	};
	const std::vector<Sheet>& Sheets() const { return m_Sheets; }   // One for each Canvas, as InterfaceTops.
	void LeaveOut(const std::function<bool(Entity top)>& isHidden); // Whole Canvases, as if they were not there.
	std::vector<Sheet>& Sheets() { return m_Sheets; }               // To show or to hide something of them.
	// In another shape Canvases are larger, and stand as much farther apart as the one that grew most.
	vec2 Stretch() const { return m_Stretch; }

	const BoxPlace* Find(Entity box) const;          // Null: it is none.
	std::optional<BoxSpot> SpotOf(Entity box) const; // Nothing: it is none.
	BoxRoom RoomIn(Entity parent) const;             // In which a Box right below it lies.
	BoxRoom RoomOf(Entity box) const;                // In which this one lies.
	// Its Box as it has to be to lie there, holding on to what it did. In a Stack only its size counts.
	Box PutTo(Entity box, const BoxSpot& spot) const;

private:
	void NotePlaces();

	const World* m_World;
	std::vector<Sheet> m_Sheets;
	vec2 m_Stretch{1.0f};
	std::unordered_map<Entity, std::pair<uint32_t, uint32_t>> m_Places; // Which box in which sheet.
};

// What somebody who draws a Box there most likely wants it to hold on to: the edge or corner that is near, the middle,
// or both sides if it goes from one to the other.
BoxAnchor AnchorFor(vec2 room, vec2 low, vec2 size);

} // namespace Engine::Editor
