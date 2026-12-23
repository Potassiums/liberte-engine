# The engine: a static library that knows nothing of the editor.
file(GLOB_RECURSE sources CONFIGURE_DEPENDS Engine/*.cpp Engine/*.h)
add_library(engine STATIC ${sources})
ApplyProjectOptions(engine)
configure_file(Engine/Core/Product.h.in ${CMAKE_CURRENT_BINARY_DIR}/Generated/Engine/Core/Product.h @ONLY)
target_include_directories(engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/Generated)
target_link_libraries(engine PUBLIC glm::glm entt_headers nvrhi PRIVATE nvrhi_vk Vulkan::Headers glfw stb_headers ${CMAKE_DL_LIBS})
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} FILES ${sources})
