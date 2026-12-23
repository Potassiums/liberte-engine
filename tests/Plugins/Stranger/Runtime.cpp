#include "Engine/PluginApi/PluginExport.h"

ENGINE_PLUGIN_EXPORT const Engine::PluginStamp* EnginePluginGetStamp()
{
	static constexpr Engine::PluginStamp s_Stamp{sizeof(Engine::PluginStamp), Engine::s_PluginMagic,
		Engine::s_PluginApiMajor, Engine::s_PluginApiMinor, "another compiler", ENGINE_PLUGIN_KEY};
	return &s_Stamp;
}
