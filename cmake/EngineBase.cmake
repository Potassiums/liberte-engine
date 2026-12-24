# engine_base: the part of the engine that keeps no state of its own (values, files, pictures, described types). The engine
# is built on it, and a plugin links it as well: that both have a copy of the code does no harm. What must exist once in a
# program, such as the log, is not in here, so a plugin that uses it by mistake does not link.
#
# Needs the targets glm::glm and stb_headers.
get_filename_component(engineSources ${CMAKE_CURRENT_LIST_DIR}/../engine ABSOLUTE)
file(GLOB sources CONFIGURE_DEPENDS ${engineSources}/Engine/Core/*.cpp ${engineSources}/Engine/Math/*.cpp
	${engineSources}/Engine/Reflect/*.cpp)
list(REMOVE_ITEM sources ${engineSources}/Engine/Core/Failures.cpp ${engineSources}/Engine/Core/Log.cpp)
list(APPEND sources ${engineSources}/Engine/Assets/Mesh.cpp ${engineSources}/Engine/Assets/SpriteSheet.cpp
	${engineSources}/Engine/Render/SpriteComponents.cpp ${engineSources}/Engine/Physics/PhysicsComponents.cpp
	${engineSources}/Engine/Audio/AudioComponents.cpp)
add_library(engine_base STATIC ${sources})
ApplyProjectOptions(engine_base)
set_target_properties(engine_base PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_features(engine_base PUBLIC cxx_std_20)
target_include_directories(engine_base PUBLIC ${engineSources})
target_link_libraries(engine_base PUBLIC glm::glm PRIVATE stb_headers)
source_group(TREE ${engineSources} FILES ${sources})
