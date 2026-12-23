# Builds a plugin outside of the engine's own build and compares the key it gets. tests/Plugins/CMakeLists.txt passes ENGINE,
# FOLDER, GENERATOR, PLATFORM, CONFIG, ASAN and KEY, the header with the key of the engine's build.
set(platform)
if(PLATFORM)
	set(platform -A ${PLATFORM})
endif()
file(REMOVE_RECURSE ${FOLDER})
execute_process(COMMAND ${CMAKE_COMMAND} -S ${ENGINE}/tests/Plugins/Outside -B ${FOLDER} -G ${GENERATOR} ${platform}
	-DENGINE_FOLDER=${ENGINE} -DENGINE_ASAN=${ASAN} COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND ${CMAKE_COMMAND} --build ${FOLDER} --config ${CONFIG} --parallel 4 COMMAND_ERROR_IS_FATAL ANY)
file(GLOB modules ${FOLDER}/Example/bin/*/Example.*.dll ${FOLDER}/Example/bin/*/Example.*.so)
list(LENGTH modules count)
file(READ ${KEY} wanted)
file(READ ${FOLDER}/PluginKey/Engine/PluginApi/Key.h key)
file(REMOVE_RECURSE ${FOLDER})
if(NOT count EQUAL 2 OR NOT key STREQUAL wanted)
	message(FATAL_ERROR "The engine would not take this plugin: ${count} modules, key ${key} instead of ${wanted}")
endif()
