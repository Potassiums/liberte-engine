# UnitTests need no graphics card; RenderTests do (a real one, or lavapipe).
file(GLOB unitSources CONFIGURE_DEPENDS Unit/*.cpp)
add_executable(UnitTests TestMain.cpp ${unitSources})
ApplyProjectOptions(UnitTests)
target_link_libraries(UnitTests PRIVATE engine doctest_headers)
target_include_directories(UnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

file(GLOB renderSources CONFIGURE_DEPENDS Render/*.cpp Render/*.h)
add_executable(RenderTests TestMain.cpp ${renderSources})
ApplyProjectOptions(RenderTests)
target_link_libraries(RenderTests PRIVATE engine doctest_headers Vulkan::Headers)
target_include_directories(RenderTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(RenderTests PRIVATE TESTS_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}")
AddShader(RenderTests Render/LitTriangle.hlsl vs VertexMain)
AddShader(RenderTests Render/LitTriangle.hlsl ps PixelMain)

# Each suite is a test of its own, so that ctest runs them side by side and names the one that fails.
function(AddSuite program suite)
	add_test(NAME ${program}.${suite} COMMAND ${program} --test-suite=${suite} --no-skipped-summary)
	set_tests_properties(${program}.${suite} PROPERTIES TIMEOUT 120 ${ARGN})
endfunction()

AddSuite(UnitTests Core)
AddSuite(UnitTests Image)
AddSuite(UnitTests Math)

set(renderEnvironment)
if(EXISTS ${CMAKE_SOURCE_DIR}/.deps/validation/install/bin)
	set(renderEnvironment "ENVIRONMENT;VK_ADD_LAYER_PATH=${CMAKE_SOURCE_DIR}/.deps/validation/install/bin")
elseif(EXISTS ${CMAKE_SOURCE_DIR}/.deps/validation/install/share/vulkan/explicit_layer.d)
	set(renderEnvironment "ENVIRONMENT;VK_ADD_LAYER_PATH=${CMAKE_SOURCE_DIR}/.deps/validation/install/share/vulkan/explicit_layer.d")
endif()
AddSuite(RenderTests Render LABELS gpu ${renderEnvironment})
AddSuite(RenderTests Window LABELS gpu ${renderEnvironment})

add_test(NAME Programs.Runtime COMMAND runtime)
add_test(NAME Programs.Editor COMMAND editor)
