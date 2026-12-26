#pragma once
// The links between Canvases (Engine::CanvasLink) while they are made: which Canvas something lies on, what on it can
// open another one, and what already does. The commands ask this, and so do the page and the Details.
#include "Engine/Interface/InterfaceComponents.h"
#include "Engine/World/World.h"

#include <optional>

namespace Engine::Editor
{

std::vector<Entity> CanvasesOf(const World& world); // In the scene's order.
// The Canvas that an entity lies on, or that it is. None: it lies on none.
Entity CanvasAround(const World& world, Entity entity);
// What is clicked where something lies: the button that it is a part of. Without one it is itself, and gets a Button
// once it is linked.
Entity ClickedAt(const World& world, Entity box);
std::vector<Entity> ButtonsOn(const World& world, Entity canvas);
// Which of the links of that Canvas is the one of `item`. A link to something that is gone is none.
std::optional<size_t> LinkBy(const World& world, Entity canvas, Entity item);
// What a player reads on it, or, if there is nothing to read, its name.
std::string WordsOn(const World& world, Entity item);
// Whether links lead from one Canvas to another, over as many others as it takes.
bool LeadsTo(const World& world, Entity from, Entity to);

inline bool SaysHowItBehaves(CanvasPurpose purpose)
{
	return purpose != CanvasPurpose::NotSet && purpose != CanvasPurpose::Custom;
}
// Whether a link from one Canvas to another means that the other one is not there when the game begins. What usually
// comes before the first one is there all the same, as a Main Menu that a Pause Menu leads back to.
bool WaitsFor(const Canvas& opened, const Canvas& from);
bool WaitsForLink(const World& world, Entity canvas); // For any that there is.

} // namespace Engine::Editor
