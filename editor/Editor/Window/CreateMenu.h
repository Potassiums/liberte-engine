#pragma once
// What a scene can be given: lights, cameras, shapes, the sky and what flat games are made of. One menu for the
// toolbar, the keys and a right click, and the way assets come into the scene.
#include "Editor/Window/Workspace.h"

namespace Engine::Editor::Ui
{

// Where the user points at in the scene, when something is to come there.
struct ScenePlace
{
	vec3 Position{0.0f};
	vec3 Normal{0.0f, 1.0f, 0.0f}; // Of the surface.
};

// Opens at the end of the picture; `at`: where. Without that at the pointer.
void OpenCreateMenu(std::optional<ImVec2> at = {});
void DrawCreateMenu(Workspace& workspace); // Once in every picture.
void CreateItems(Workspace& workspace);    // The same as items of another menu.

// The viewport says in every picture where things would come, if the menu was opened over it and otherwise.
void SetCreationPlace(std::function<ScenePlace(std::optional<ImVec2> pointer)> placeOf);

// Puts an asset into the scene: a copy of a prefab, a model with all its parts, a mesh, a picture as a sprite, an
// effect of particles, a material or a script onto what is there. False: it is of a kind that has no place in a scene,
// which is not said to anybody.
bool CanPlaceAsset(const Workspace& workspace, AssetId asset);
void PlaceAsset(Workspace& workspace, AssetId asset, const ScenePlace& place, Entity thing = Entity::None);
// Below that entity, and where it stands.
void PlacePrefab(Workspace& workspace, AssetId prefab, EntityId parent, const Transform& at = {});
// To those of them that have it not yet.
void GiveScript(Workspace& workspace, const std::vector<EntityId>& entities, AssetId script);

} // namespace Engine::Editor::Ui
