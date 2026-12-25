#pragma once
// Everything about what is selected: the components of entities, or what can be set of an asset.
#include "Editor/Window/ComponentSections.h"
#include "Editor/Window/EffectPanel.h"
#include "Editor/Window/Panel.h"

namespace Engine::Editor::Ui
{

class DetailsPanel final : public Panel
{
public:
	void Update(Workspace& workspace) override;
	void Draw(Workspace& workspace) override;
	void DrawPictures(Workspace& workspace, nvrhi::ICommandList* commands)
	{
		m_Effect.DrawPictures(workspace, commands);
	}

private:
	void DrawEntities(Workspace& workspace);
	void DrawAsset(Workspace& workspace, const AssetEntry& entry);
	void DrawFilter(float reservedAtRight);
	void AcceptScripts(Workspace& workspace, const std::vector<EntityId>& entities);

	ComponentSections m_Sections;
	ComponentMenu m_Adding;
	PrefabRow m_Prefab;
	SoundPlayer m_SoundPlayer;
	ScriptPanel m_Script;
	EffectPanel m_Effect;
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
