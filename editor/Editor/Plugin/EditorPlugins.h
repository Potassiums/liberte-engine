#pragma once
// The plugins of the open project, with what their modules for the editor add.
#include "Editor/PluginApi/EditorPlugin.h"
#include "Engine/Plugin/PluginLoader.h"

namespace Engine::Editor
{

class Session;

class EditorPlugins final : public PluginLoader
{
public:
	EditorPlugins(Session& session, PluginTargets targets, PluginFolders folders);
	~EditorPlugins() override { UnloadAll(); } // While what is below still is there.

private:
	Result<void> LoadMore(LoadedPlugin& plugin, const PluginManifest& manifest) override;
	void StopMore(LoadedPlugin& plugin) override;
	void RemoveMore(LoadedPlugin& plugin) override;
	void TellSettingsChanged(LoadedPlugin& plugin) override;

	Session& m_Session;
};

} // namespace Engine::Editor
