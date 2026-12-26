# What a plugin is built with: the headers it may use, and AddEnginePlugin. docs/PLUGIN.md says how plugins work.
#
# C++ types cross the border between the program and a plugin, so both have to be built from the same headers. Their key,
# a checksum over all of them, is compiled into both and compared before a plugin is used.
get_filename_component(engineRoot ${CMAKE_CURRENT_LIST_DIR}/.. ABSOLUTE)

file(GLOB pluginHeaders CONFIGURE_DEPENDS ${engineRoot}/engine/Engine/Core/*.h ${engineRoot}/engine/Engine/Math/*.h
	${engineRoot}/engine/Engine/Reflect/*.h ${engineRoot}/engine/Engine/Input/*.h
	${engineRoot}/engine/Engine/PluginApi/*.h ${engineRoot}/editor/Editor/PluginApi/*.h)
list(APPEND pluginHeaders ${engineRoot}/editor/Editor/Commands/CommandText.h)
foreach(name World/Entity World/PrefabAsset World/Transform Assets/Asset Assets/Mesh Assets/Material Assets/Texture
	Assets/SpriteSheet Assets/Model Animation/Animation Animation/Animator Animation/GraphPlay
	Animation/Skeleton Animation/SpriteAnimator
	Modelling/EditMesh Modelling/ModellingComponents Render/Components Render/SpriteComponents Sky/Atmosphere
	Physics/PhysicsComponents Audio/AudioComponents Audio/Sound Interface/InterfaceComponents
	Particles/ParticleEffect Particles/ParticleSource)
	list(APPEND pluginHeaders ${engineRoot}/engine/Engine/${name}.h)
endforeach()

set(pluginKeyHeader ${CMAKE_CURRENT_BINARY_DIR}/PluginKey/Engine/PluginApi/Key.h)
add_custom_command(OUTPUT ${pluginKeyHeader}
	COMMAND ${CMAKE_COMMAND} -DROOT=${engineRoot} -DOUTPUT=${pluginKeyHeader} "-DHEADERS=${pluginHeaders}"
		-P ${CMAKE_CURRENT_LIST_DIR}/WritePluginKey.cmake
	DEPENDS ${pluginHeaders} ${CMAKE_CURRENT_LIST_DIR}/WritePluginKey.cmake
	COMMENT "Key of the headers for plugins"
	VERBATIM)
add_custom_target(plugin_key DEPENDS ${pluginKeyHeader})
set_target_properties(plugin_key PROPERTIES PLUGIN_HEADERS "${pluginHeaders}")

add_library(engine_plugin_api INTERFACE)
add_dependencies(engine_plugin_api plugin_key)
target_include_directories(engine_plugin_api INTERFACE ${CMAKE_CURRENT_BINARY_DIR}/PluginKey)
target_link_libraries(engine_plugin_api INTERFACE engine_base)

add_library(editor_plugin_api INTERFACE)
target_include_directories(editor_plugin_api INTERFACE ${engineRoot}/editor)
target_link_libraries(editor_plugin_api INTERFACE engine_plugin_api)

# Builds of different kinds do not fit together, so each has a folder of its own: windows-x64, windows-x64-debug, ...
# PluginStamp.h says the same in C++.
if(WIN32)
	set(pluginPlatform windows)
elseif(APPLE)
	set(pluginPlatform macos)
else()
	set(pluginPlatform linux)
endif()
if("${CMAKE_SYSTEM_PROCESSOR};${CMAKE_GENERATOR_PLATFORM};${CMAKE_OSX_ARCHITECTURES}" MATCHES "ARM64|arm64|aarch64")
	string(APPEND pluginPlatform -arm64)
else()
	string(APPEND pluginPlatform -x64)
endif()
string(APPEND pluginPlatform $<$<CONFIG:Debug>:-debug> $<$<BOOL:${ENGINE_ASAN}>:-asan>)

# AddEnginePlugin(name FOLDER <where> MANIFEST <Plugin.json> [RUNTIME sources...] [EDITOR sources...])
# Makes the targets <name>Runtime and <name>Editor, whichever have sources, and puts the whole plugin into FOLDER.
function(AddEnginePlugin name)
	cmake_parse_arguments(PARSE_ARGV 1 arg "" "FOLDER;MANIFEST" "RUNTIME;EDITOR")
	# By itself, because the two modules are built at the same time and would copy it over each other.
	get_filename_component(manifest ${arg_MANIFEST} ABSOLUTE)
	add_custom_target(${name}Manifest
		COMMAND ${CMAKE_COMMAND} -E make_directory ${arg_FOLDER}
		COMMAND ${CMAKE_COMMAND} -E copy_if_different ${manifest} ${arg_FOLDER}/Plugin.json VERBATIM)
	foreach(part Runtime Editor)
		string(TOUPPER ${part} upper)
		string(TOLOWER ${part} lower)
		if(NOT arg_${upper})
			continue()
		endif()
		set(target ${name}${part})
		add_library(${target} MODULE ${arg_${upper}})
		ApplyProjectOptions(${target})
		string(REPLACE runtime engine api ${lower})
		target_link_libraries(${target} PRIVATE ${api}_plugin_api)
		set_target_properties(${target} PROPERTIES OUTPUT_NAME ${name}.${part} PREFIX "" CXX_VISIBILITY_PRESET hidden
			LIBRARY_OUTPUT_DIRECTORY ${arg_FOLDER}/bin/${pluginPlatform})
		add_dependencies(${target} ${name}Manifest)
	endforeach()
endfunction()
