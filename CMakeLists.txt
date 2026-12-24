cmake_minimum_required(VERSION 3.28...4.4)

include(cmake/Product.cmake)
project(GameEngine VERSION ${PRODUCT_VERSION} LANGUAGES C CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
	message(FATAL_ERROR "Only 64-bit builds are supported.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

option(ENGINE_WARNINGS_AS_ERRORS "Fail the build on a warning in the project's own code" ON)
option(ENGINE_ASAN "Build with AddressSanitizer" OFF)
option(ENGINE_UBSAN "Build with UndefinedBehaviorSanitizer (GCC and Clang only)" OFF)

include(cmake/BuildOptions.cmake)
include(cmake/Dependencies.cmake)
include(cmake/Shaders.cmake)
include(cmake/EmbedFile.cmake)
include(cmake/StampFiles.cmake)
include(cmake/EngineBase.cmake)
include(cmake/PluginApi.cmake)

add_subdirectory(engine)
add_subdirectory(editor)
add_subdirectory(runtime)

enable_testing()
add_subdirectory(tests)
