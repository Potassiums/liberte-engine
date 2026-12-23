#pragma once
// To be included by one source file of each module, which then says which class is the plugin:
//
//     ENGINE_PLUGIN(TerrainPlugin)              the module for games
//     ENGINE_EDITOR_PLUGIN(TerrainEditorPlugin) the module for the editor
#include "Engine/PluginApi/Key.h" // Made while building: cmake/PluginApi.cmake.
#include "Engine/PluginApi/Plugin.h"
#include "Engine/PluginApi/PluginStamp.h"

#ifdef _WIN32
#define ENGINE_PLUGIN_EXPORT extern "C" __declspec(dllexport)
#else
#define ENGINE_PLUGIN_EXPORT extern "C" __attribute__((visibility("default")))
#endif

#define ENGINE_PLUGIN_STAMP()                                                                                          \
	ENGINE_PLUGIN_EXPORT const Engine::PluginStamp* EnginePluginGetStamp()                                             \
	{                                                                                                                  \
		static constexpr Engine::PluginStamp s_Stamp{sizeof(Engine::PluginStamp), Engine::s_PluginMagic,               \
			Engine::s_PluginApiMajor, Engine::s_PluginApiMinor, Engine::s_PluginBuild, ENGINE_PLUGIN_KEY};             \
		return &s_Stamp;                                                                                               \
	}

#define ENGINE_PLUGIN(Class)                                                                                           \
	ENGINE_PLUGIN_STAMP()                                                                                              \
	ENGINE_PLUGIN_EXPORT Engine::Plugin* EnginePluginCreate()                                                          \
	{                                                                                                                  \
		return new Class();                                                                                            \
	}

#define ENGINE_EDITOR_PLUGIN(Class)                                                                                    \
	ENGINE_PLUGIN_STAMP()                                                                                              \
	ENGINE_PLUGIN_EXPORT Engine::Editor::EditorPlugin* EnginePluginCreateEditor()                                      \
	{                                                                                                                  \
		return new Class();                                                                                            \
	}
