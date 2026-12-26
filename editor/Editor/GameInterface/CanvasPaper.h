#pragma once
// What the Interface page shows: which entities of a scene belong to what is seen on the screen, and where the Canvases
// among them lie on its paper. The page, its outliner, the main Outliner and the commands all ask this.
#include "Engine/Interface/InterfaceComponents.h"
#include "Engine/World/World.h"

#include <unordered_set>

namespace Engine::Editor
{

// Everything with a Canvas or a Box and all below it, folders of Canvases, and groups that hold nothing else.
class InterfaceParts
{
public:
	explicit InterfaceParts(const World& world);

	bool Contains(Entity entity) const { return m_All.contains(entity); }
	bool IsFolder(Entity entity) const { return m_Folders.contains(entity); } // It keeps Canvases together.
	Entity FolderOf(Entity entity) const;                                     // Right around it. None: it lies in none.
	const std::vector<Entity>& Tops() const { return m_Tops; } // Those that lie in no other, in the scene's order.
	size_t Canvases() const { return m_Canvases; }

private:
	const World& m_World;
	std::unordered_set<Entity> m_All, m_Folders;
	std::vector<Entity> m_Tops;
	size_t m_Canvases = 0;
};

struct CanvasSpot
{
	Entity Top = Entity::None; // The Canvas, or the Box without one with which an interface begins.
	vec2 Corner{0.0f};
	vec2 Size{0.0f};
	bool IsPlaced = false; // Else it stands where there was room.
};
// In the scene's order. Those that nobody placed, and copies that lie right on what they were made of, stand in a row
// to the right of the others.
std::vector<CanvasSpot> SpotsOnPaper(const World& world);

// How far apart Canvases of that size stand if nobody says otherwise.
float GapFor(vec2 size);
// Where another one of that size goes: beside those in the folder, or, if there are none or it is None, beside all.
vec2 FreeSpot(const World& world, vec2 size, Entity folder);

} // namespace Engine::Editor
