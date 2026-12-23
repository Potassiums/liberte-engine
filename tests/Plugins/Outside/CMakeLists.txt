# The example plugin as a project of its own, the way somebody else's plugin is built. BuildOutside.cmake runs it.
cmake_minimum_required(VERSION 3.28...4.4)
project(OutsidePlugin LANGUAGES C CXX)
include(${ENGINE_FOLDER}/cmake/EnginePlugin.cmake)
set(example ${CMAKE_CURRENT_SOURCE_DIR}/../Example)
AddEnginePlugin(Example FOLDER ${CMAKE_BINARY_DIR}/Example MANIFEST ${example}/Plugin.json RUNTIME ${example}/Runtime.cpp
	EDITOR ${example}/Editor.cpp)
