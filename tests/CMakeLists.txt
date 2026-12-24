# UnitTests need no graphics card; RenderTests do (a real one, or lavapipe).
file(GLOB unitSources CONFIGURE_DEPENDS Unit/*.cpp Unit/*.h Editor/*.cpp)
if(WIN32)
	# Tests::ChildProcess is not written for other systems yet (docs/STATUS.md).
	file(GLOB programSources CONFIGURE_DEPENDS Programs/*.cpp)
	list(APPEND unitSources ${programSources})
endif()
add_executable(UnitTests TestMain.cpp ${unitSources})
ApplyProjectOptions(UnitTests)
target_link_libraries(UnitTests PRIVATE editor_core doctest_headers imgui)
target_include_directories(UnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(UnitTests PRIVATE EDITOR_PROGRAM="$<TARGET_FILE:editor>"
	TESTS_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}")
add_dependencies(UnitTests editor)
add_subdirectory(Plugins)

file(GLOB renderSources CONFIGURE_DEPENDS Render/*.cpp Render/*.h)
if(WIN32)
	list(APPEND renderSources Programs/ChildProcess.cpp)
endif()
add_executable(RenderTests TestMain.cpp ${renderSources})
ApplyProjectOptions(RenderTests)
target_link_libraries(RenderTests PRIVATE editor_core doctest_headers Vulkan::Headers glfw imgui)
target_include_directories(RenderTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
# New pictures go to a folder of this build's own, because the tests of two builds may run at the same time.
get_filename_component(buildName ${CMAKE_BINARY_DIR} NAME)
add_dependencies(RenderTests editor)
target_compile_definitions(RenderTests PRIVATE EDITOR_PROGRAM="$<TARGET_FILE:editor>"
	TESTS_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}"
	OUTPUT_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}/Output/${buildName}-$<CONFIG>")
AddShader(RenderTests Render/LitTriangle.hlsl vs VertexMain)
AddShader(RenderTests Render/LitTriangle.hlsl ps PixelMain)

# On Windows every test is started by TestStarter, so that none can open a window whatever goes wrong.
set(testStarter)
if(WIN32)
	add_executable(TestStarter Starter/Main.cpp)
	# In place of the options of all other targets: it must not need a sanitizer's DLL, nor any other.
	set_target_properties(TestStarter PROPERTIES COMPILE_OPTIONS "/utf-8;/W4;/WX" MSVC_RUNTIME_LIBRARY MultiThreaded)
	set(testStarter TestStarter)
endif()

# AddProgramTest(name program [arguments]). One that hangs is stopped after five minutes: with AddressSanitizer, on a computer
# that has other work too, the slowest take more than two.
function(AddProgramTest name program)
	add_test(NAME ${name} COMMAND ${testStarter} $<TARGET_FILE:${program}> ${ARGN})
	set_tests_properties(${name} PROPERTIES TIMEOUT 300)
endfunction()

# Each suite is a test of its own, so that ctest runs them side by side and names the one that fails.
function(AddSuite program suite)
	AddProgramTest(${program}.${suite} ${program} --test-suite=${suite} --no-skipped-summary)
	if(ARGN)
		set_tests_properties(${program}.${suite} PROPERTIES ${ARGN})
	endif()
	set_property(GLOBAL APPEND PROPERTY ${program}Suites ${suite})
endfunction()

# Fails when a program has tests in no suite named here: they would never run.
function(CheckNothingIsLeftOut program)
	get_property(suites GLOBAL PROPERTY ${program}Suites)
	list(JOIN suites "," suites)
	AddProgramTest(${program}.NothingLeftOut ${program} --test-suite-exclude=${suites} --count)
	set_tests_properties(${program}.NothingLeftOut PROPERTIES PASS_REGULAR_EXPRESSION "filters: 0")
endfunction()

if(WIN32)
	AddProgramTest(Tests.OpenNoWindows TestStarter --error-mode)
	set_tests_properties(Tests.OpenNoWindows PROPERTIES
		PASS_REGULAR_EXPRESSION "missing DLL: no window, crash: no window")
endif()

AddSuite(UnitTests Animation)
AddSuite(UnitTests Animator)
AddSuite(UnitTests Assets)
AddSuite(UnitTests Core)
AddSuite(UnitTests Image)
AddSuite(UnitTests Input)
AddSuite(UnitTests Json)
AddSuite(UnitTests Math)
AddSuite(UnitTests Reflect)
AddSuite(UnitTests Render)
AddSuite(UnitTests World)
AddSuite(UnitTests Scene)
AddSuite(UnitTests Sky)
AddSuite(UnitTests Sprites)
AddSuite(UnitTests Game)
AddSuite(UnitTests Physics)
AddSuite(UnitTests Projects)
AddSuite(UnitTests Playing)
AddSuite(UnitTests Plugins)
AddSuite(UnitTests Queries)
AddSuite(UnitTests Session)
AddSuite(UnitTests View)
AddSuite(UnitTests Gizmo)
AddSuite(UnitTests Modelling PROCESSORS 4) # Both work on several threads themselves.
AddSuite(UnitTests Forms PROCESSORS 4)
AddSuite(UnitTests MeshCommands)
AddSuite(UnitTests AssetCommands)
AddSuite(UnitTests AnimationCommands)
AddSuite(UnitTests AtmosphereCommands)
AddSuite(UnitTests SpriteCommands)
AddSuite(UnitTests PhysicsCommands)
AddSuite(UnitTests Automation)
AddSuite(UnitTests Window)
AddSuite(UnitTests ModellingMode)
AddSuite(UnitTests Start)
AddSuite(UnitTests FileCommands)
if(WIN32)
	AddSuite(UnitTests Programs)
endif()

set(renderEnvironment)
if(EXISTS ${CMAKE_SOURCE_DIR}/.deps/validation/install/bin)
	set(renderEnvironment "ENVIRONMENT;VK_ADD_LAYER_PATH=${CMAKE_SOURCE_DIR}/.deps/validation/install/bin")
elseif(EXISTS ${CMAKE_SOURCE_DIR}/.deps/validation/install/share/vulkan/explicit_layer.d)
	set(renderEnvironment "ENVIRONMENT;VK_ADD_LAYER_PATH=${CMAKE_SOURCE_DIR}/.deps/validation/install/share/vulkan/explicit_layer.d")
endif()
AddSuite(RenderTests Render LABELS gpu ${renderEnvironment})
AddSuite(RenderTests Scenes LABELS gpu ${renderEnvironment})
AddSuite(RenderTests Atmosphere LABELS gpu ${renderEnvironment})
AddSuite(RenderTests Characters LABELS gpu ${renderEnvironment})
AddSuite(RenderTests Screenshots LABELS gpu ${renderEnvironment})
AddSuite(RenderTests Overlay LABELS gpu ${renderEnvironment})
AddSuite(RenderTests Sprites LABELS gpu ${renderEnvironment})
AddSuite(RenderTests Window LABELS gpu ${renderEnvironment})
AddSuite(RenderTests Interface LABELS gpu ${renderEnvironment})
AddSuite(RenderTests EditorWindow LABELS gpu ${renderEnvironment})
AddSuite(RenderTests StartScreens LABELS gpu ${renderEnvironment})

CheckNothingIsLeftOut(UnitTests)
CheckNothingIsLeftOut(RenderTests)

AddProgramTest(Programs.Runtime runtime)
# Without an option it would open its window.
AddProgramTest(Programs.Editor editor --version)

add_test(NAME Build.NeedsNoNetworkAgain COMMAND ${CMAKE_COMMAND} -DENGINE=${CMAKE_SOURCE_DIR}
	-DFOLDER=${CMAKE_BINARY_DIR}/Offline-$<CONFIG> -DGENERATOR=${CMAKE_GENERATOR} -DPLATFORM=${CMAKE_GENERATOR_PLATFORM}
	-DDXC=${ENGINE_DXC} -P ${CMAKE_CURRENT_SOURCE_DIR}/ConfigureOffline.cmake)
set_tests_properties(Build.NeedsNoNetworkAgain PROPERTIES TIMEOUT 300)
