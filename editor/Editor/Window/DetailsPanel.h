#pragma once
// Everything about what is selected: the components of entities, or what can be set of an asset.
#include "Editor/Window/ComponentSections.h"
#include "Editor/Window/GameInterface/InterfaceDetails.h"
#include "Editor/Window/Panel.h"

namespace Engine::Editor::Ui
{

class DetailsPanel final : public Panel
{
public:
	explicit DetailsPanel(Workspace& workspace)
		: m_Interface(workspace)
	{
	}

	void Update(Workspace& workspace) override;
	void Draw(Workspace& workspace) override;

private:
	void DrawEntities(Workspace& workspace);
	void DrawComponents(
		Workspace& workspace, const std::vector<Entity>& entities, const PrefabPart* part, bool isDesigned);
	void DrawAsset(Workspace& workspace, const AssetEntry& entry);
	void DrawEffect(Workspace& workspace, const AssetEntry& entry); // In short: it is made on a page of its own.
	void DrawFilter(float reservedAtRight);
	void AcceptScripts(Workspace& workspace, const std::vector<EntityId>& entities);

	ComponentSections m_Sections;
	InterfaceDetails m_Interface; // Of what is seen on the screen of a game.
	ComponentMenu m_Adding;
	PrefabRow m_Prefab;
	SoundPlayer m_SoundPlayer;
	ScriptPanel m_Script;
	PropertyRows::Filter m_Filter;
	std::vector<EntityId> m_Selected; // The last time.

	// What an asset's file holds, with what is being changed in it.
	AssetId m_Asset;
	uint64_t m_AssetRevision = 0;
	std::optional<AnyValue> m_AssetValues;
	std::string m_AssetProblem;
	Json m_AssetChanges = Json::MakeObject(); // Not written yet.
};

} // namespace Engine::Editor::Ui
