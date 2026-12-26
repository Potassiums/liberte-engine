#pragma once
// The components of entities, each under a heading that folds, with what can be done to all of it at the right.
#include "Editor/Window/ParameterRows.h"
#include "Editor/Window/PrefabParts.h"
#include "Editor/Window/PropertyRows.h"
#include "Editor/Window/ScriptRows.h"
#include "Editor/Window/SoundPlayer.h"

namespace Engine::Editor::Ui
{

class ComponentSections
{
public:
	// One of a type that all of these entities have; the main one is the last. Returns how many of its fields are
	// listed; with a filter that leaves none there is no heading either.
	// `part`: if it is one entity in a copy of a prefab. `without`: fields that somebody else draws in another way; if
	// that leaves none there is no heading either.
	size_t Draw(Workspace& workspace, const std::vector<Entity>& entities, const ComponentType& type,
		const PropertyRows::Filter& filter, const std::string& heading = {}, const PrefabPart* part = nullptr,
		std::span<const std::string_view> without = {});
	// One that only its original in the prefab has.
	void DrawRemoved(Workspace& workspace, const PrefabPart& part, const std::string& component);
	// What could not be understood of an entity.
	void DrawKept(Workspace& workspace, Entity entity, const KeptComponent& kept);
	void CarryOut() { m_Rows.CarryOut(); } // After all of them.
	PropertyRows& Rows() { return m_Rows; }

	// Another look for the values of the same kind: how a heading folds is remembered by this name.
	bool BeginSection(
		const std::string& name, const std::string& heading, Icon icon, const std::string& remark, bool hasMenu);

private:
	void DrawMenu(Workspace& workspace, const std::vector<EntityId>& ids, const ComponentType& type,
		const PropertySource& source, bool isChanged, bool isNew);

	PropertyRows m_Rows;
	SoundPlayer m_SoundPlayer; // Above the values of a SoundSource.
	ScriptRows m_Scripts;      // In place of the values of Scripts: what counts of them is what the scripts want.
	AnimatorRows m_OfGraph;    // Below the values of an Animator, in place of its list of Parameters.
	ParticleRows m_OfEffect;   // The same of a ParticleSource.
	std::unordered_set<std::string> m_Folded;
};

// Which components and scripts there are to give an entity, as a menu that OpenPopup opens.
class ComponentMenu
{
public:
	void Open();
	void Draw(Workspace& workspace, const std::vector<EntityId>& entities, ImVec2 at);

private:
	std::string m_Words;
	bool m_IsAsked = false;
	int m_Row = 0;
};

} // namespace Engine::Editor::Ui
