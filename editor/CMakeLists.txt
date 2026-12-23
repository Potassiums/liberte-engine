# The editor: a program on top of the engine. Nothing in engine/ or runtime/ may include or link anything from here.
# All of it but the start is a library, so that the tests can run it without a window.
file(GLOB_RECURSE sources CONFIGURE_DEPENDS Editor/*.cpp Editor/*.h)
list(REMOVE_ITEM sources ${CMAKE_CURRENT_SOURCE_DIR}/Editor/Main.cpp)
add_library(editor_core STATIC ${sources})
ApplyProjectOptions(editor_core)
target_include_directories(editor_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(editor_core PUBLIC engine editor_plugin_api PRIVATE $<$<BOOL:${WIN32}>:ws2_32>)
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} FILES ${sources})

add_executable(editor Editor/Main.cpp)
ApplyProjectOptions(editor)
target_link_libraries(editor PRIVATE editor_core)
