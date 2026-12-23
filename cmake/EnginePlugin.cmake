# For a plugin with a repository of its own. Its CMakeLists.txt includes this file from the engine's source folder, after its
# project(), and has AddEnginePlugin (PluginApi.cmake) then:
#
#     include(${ENGINE_FOLDER}/cmake/EnginePlugin.cmake)
#     AddEnginePlugin(Terrain FOLDER ${CMAKE_BINARY_DIR}/Terrain MANIFEST Plugin.json RUNTIME Runtime.cpp)
#
# The engine itself is not built. A plugin has to be built from the same source and by the same compiler as the engine it is
# for, and in the same kind of build: debug, release or with AddressSanitizer.
option(ENGINE_WARNINGS_AS_ERRORS "Fail the build on a warning in the engine's and the plugin's code" ON)
option(ENGINE_ASAN "Build with AddressSanitizer" OFF)
option(ENGINE_UBSAN "Build with UndefinedBehaviorSanitizer (GCC and Clang only)" OFF)

include(${CMAKE_CURRENT_LIST_DIR}/BuildOptions.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/BaseDependencies.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/EngineBase.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/PluginApi.cmake)
