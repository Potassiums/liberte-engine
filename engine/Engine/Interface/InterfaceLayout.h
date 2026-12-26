#pragma once
// Where everything of an interface lies. What draws it, what finds out what the mouse is over, the editor's paper and
// the commands all ask this one function, so that they never disagree.
#include "Engine/Interface/InterfaceComponents.h"
#include "Engine/Interface/TextLines.h"
#include "Engine/World/World.h"

#include <optional>
#include <span>
#include <unordered_map>

namespace Engine
{

// How something flat lies on something else: shifted, turned, and larger or smaller.
struct FlatPlace
{
	vec2 X{1, 0};  // Where one unit to the right goes,
	vec2 Y{0, 1};  // one unit down,
	vec2 At{0.0f}; // and the corner.

	vec2 operator()(vec2 point) const { return X * point.x + Y * point.y + At; }
	vec2 Turned(vec2 direction) const { return X * direction.x + Y * direction.y; }
	FlatPlace operator*(const FlatPlace& inner) const // First `inner`, then this.
	{
		return {Turned(inner.X), Turned(inner.Y), (*this)(inner.At)};
	}
	// Nothing if everything lies on a line in it.
	std::optional<FlatPlace> Inverse() const;
	bool IsUpright() const { return X.y == 0 && Y.x == 0; }
};

struct CanvasPlace // A Canvas, and how it lies on the picture.
{
	Entity Source = Entity::None; // None: of Boxes that have no Canvas above them.
	const Canvas* Component = nullptr;
	vec2 Room{0.0f};    // How large it is in its own units: its Size, or more in one direction.
	FlatPlace Place;    // From its units to pixels.
	uint32_t First = 0; // Of the boxes,
	uint32_t Count = 0;
};

struct BoxPlace
{
	Entity Source = Entity::None;
	uint32_t Canvas = 0; // In InterfaceLayout.Canvases.
	int Parent = -1;     // The box around it. -1: it lies right on the Canvas.
	vec2 Low{0.0f};      // Its upper left corner in what is around it, before it is turned.
	vec2 Size{0.0f};
	FlatPlace Place;        // From its own units, which begin in its corner, to pixels.
	vec4 Tint{1.0f};        // With its opacity, and with what is around it.
	int Clip = -1;          // The box at whose edges it ends. -1: none.
	bool IsShown = true;    // It, and all around it.
	bool IsInStack = false; // Its place comes from that.
	const Box* Component = nullptr;
	const Picture* Fill = nullptr;
	const Label* Writing = nullptr;
	const Button* Pressable = nullptr;
	int Frame = 0;                         // Of its Picture.
	std::shared_ptr<const TextLines> Text; // Null: it has no Label.

	bool Contains(vec2 pixel) const;
};

struct InterfaceLayout
{
	vec2 Pixels{0.0f};
	vec2 CutLow{0.0f};                 // Nothing of it is seen outside of this part of the picture:
	vec2 CutHigh{0.0f};                // all of it, or as much as the paper takes.
	std::vector<CanvasPlace> Canvases; // In the order in which they are drawn,
	std::vector<BoxPlace> Boxes;       // and these too.

	const BoxPlace* Find(Entity entity) const;
	// The one on top that is seen there and that `counts`. Null: there is none.
	template <class Counts>
	const BoxPlace* At(vec2 pixel, Counts&& counts) const
	{
		for (size_t i = Boxes.size(); i-- > 0;)
			if (Boxes[i].IsShown && counts(Boxes[i]) && IsSeen(Boxes[i], pixel))
				return &Boxes[i];
		return nullptr;
	}

private:
	bool IsSeen(const BoxPlace& box, vec2 pixel) const; // It contains it, and so does all at whose edges it ends.
};

struct ButtonLook // How far it is on its way to looking like that, from 0 to 1.
{
	float Chosen = 0;
	float Pressed = 0;
	float Disabled = 0;
};

struct LayoutOptions
{
	const std::unordered_map<Entity, ButtonLook>* Looks = nullptr; // Null: as long as no game is played.
	// Only this Canvas or, if it is a Box without one, what lies below that. Shown or not. None: all that are shown.
	Entity Only = Entity::None;
	// Of that one, in place of the picture's size: how large its picture is, and where on the other one it lies.
	std::optional<FlatPlace> Paper;
};

// The world has to stay as it is for as long as the answer is used. `pixels`: how large the picture is.
InterfaceLayout LayOut(const World& world, TextBook& texts, vec2 pixels, const LayoutOptions& options = {});

// What interfaces begin with, in the order in which they are drawn, those that are not shown as well: entities with a
// Canvas, and those with a Box that has neither a Canvas nor another Box above it.
std::vector<Entity> InterfaceTops(const World& world);

// How many pixels one unit of the Canvas is on a picture of that size.
float UnitOf(const Canvas& canvas, vec2 pixels);

// The Box that lies at `low` with `size` in what is around it, which is `room` large, and holds on to it as before. Of
// one in a Stack only the size counts.
Box Placed(Box box, vec2 room, vec2 low, vec2 size);
// Where a Box lies in such a room if no Stack and no content decides.
std::pair<vec2, vec2> RectOf(const Box& box, vec2 room);

} // namespace Engine
