#pragma once
// What the Animation Graph of an Animator is told, in Details: a row for each parameter that the graph has. Its value
// is the graph's own start value until the entity is given another one, and that alone is kept in Animator::Parameters.
#include "Editor/Window/PropertyRows.h"
#include "Engine/Animation/Animator.h"

namespace Engine::Editor::Ui
{

class AnimatorRows
{
public:
	// Of entities that all have an Animator; the main one is the last. `animator`: this component, and if it is one of
	// a copy of a prefab what is different there. Returns how many parameters are listed. With `isShown` false they are
	// only counted.
	size_t Draw(Workspace& workspace, const std::vector<Entity>& entities, const PropertySource& animator,
		PropertyRows& rows, const PropertyRows::Filter& filter, bool isShown = true);
	size_t CountChanged(Workspace& workspace, const std::vector<Entity>& entities, const PropertySource& animator);

private:
	class Form;

	// Null: they have none, or not the same one, or it cannot be read.
	const AnimationGraph* GraphOf(Workspace& workspace, const std::vector<Entity>& entities);
	bool DrawHead(const std::string& remark); // True: it is unfolded.
	void DrawUnknown(
		Workspace& workspace, const std::vector<EntityId>& ids, const std::string& name, PropertyRows& rows);

	std::shared_ptr<const AnimationGraph> m_Graph; // Held, or it would be read again for every picture.
	bool m_IsFolded = false;
};

} // namespace Engine::Editor::Ui
