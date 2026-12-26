#pragma once
// The collision layers of a project, and what passes through what.
#include "Editor/Window/Workspace.h"
#include "Engine/Physics/PhysicsComponents.h"

#include <functional>
#include <unordered_set>

namespace Engine::Editor::Ui
{

class LayersPage
{
public:
	void Draw();
	void CarryOut(Workspace& workspace); // What was done in it, after all is drawn.

	const std::vector<CollisionLayer>* Layers = nullptr; // Good while it is drawn.

private:
	void DrawLayer(size_t index);

	std::unordered_set<std::string> m_Unfolded; // By their names.
	std::vector<std::function<void(std::vector<CollisionLayer>& all)>> m_Changes;
};

// Whether they pass through each other. One of the two has to say so.
bool IsIgnored(const CollisionLayer& one, const CollisionLayer& other);
void SetIgnored(CollisionLayer& one, CollisionLayer& other, bool isIgnored);

} // namespace Engine::Editor::Ui
