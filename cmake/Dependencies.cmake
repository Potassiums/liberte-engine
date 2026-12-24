# Third-party code, each pinned to a commit and a checksum. Licences: THIRD_PARTY.md, which lists the same set.
# Archives are kept in .deps/, so another build folder or a cleaned one does not download them again.
include(${CMAKE_CURRENT_LIST_DIR}/BaseDependencies.cmake)

# --- graphics ---
DeclareDependency(vulkan_headers # v1.4.352, the version NVRHI asks for
	https://github.com/KhronosGroup/Vulkan-Headers/archive/015e25c3c91b70eb1a754d36fb14c4ba6ad9b0b9.tar.gz
	666700236101d288dea8bb080c6f8039467cb1d29ea1e1aae6f93a819f4f9029)
DeclareDependency(nvrhi # main, 12 November 2026
	https://github.com/NVIDIA-RTX/NVRHI/archive/648f745142a929a1a61c91799a3be1f6969bbcf8.tar.gz
	acde87c5a72199eae1335df8c2e421c3ca59cebbf240dd86282274d0e758a9ce)
set(NVRHI_WITH_DX12 OFF CACHE BOOL "" FORCE)
set(NVRHI_INSTALL OFF CACHE BOOL "" FORCE)

# --- window and input ---
DeclareDependency(glfw # 3.5.1
	https://github.com/glfw/glfw/archive/d9d6f0f1f967807ffade6598ea9a631ebaf37a56.tar.gz
	96722514789b1aa1ad9c4debd874450156ea457aea691e546ffaf5b53892d5a3)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)

# --- the editor's interface ---
DeclareDependency(imgui # 1.93.1, the branch with docking
	https://github.com/ocornut/imgui/archive/144727fad6ded3055d388dadc4072c9c25ee1891.tar.gz
	030bb83d923df2e51ab9ec0b899675ec677b7644caf93851f13994a0723b3ce5 NO_BUILD_SCRIPT)

# --- entities ---
DeclareDependency(entt # 4.0.0
	https://github.com/skypjack/entt/archive/85c6bba014049b5de8fad49d25424df2f1f6a8c1.tar.gz
	1160aaa50e9f28dc0e250079d6bc507e1566a9ee6db5f4f968a29d357ef17a00 NO_BUILD_SCRIPT)

# --- physics ---
DeclareDependency(jolt # 5.7.0
	https://github.com/jrouwe/JoltPhysics/archive/cf16769bb0ede9c45d57d06068ff0689e9702f5c.tar.gz
	4a6b3fed152fd0fa3d9a855f0e8ed06e74ecd5fa1021ae2e1fc3249c30d769bd SCRIPT_IN Build)
block()
	# The same input has to give the same game, whatever compiled it and wherever it runs.
	set(CROSS_PLATFORM_DETERMINISTIC ON)
	# A game runs on every processor that Windows 11 runs on, so nothing newer than SSE 4.2 is asked for.
	foreach(option USE_AVX USE_AVX2 USE_AVX512 USE_LZCNT USE_TZCNT USE_F16C USE_FMADD)
		set(${option} OFF)
	endforeach()
	# Built like the rest of the program, or its classes could not be derived from.
	set(CPP_EXCEPTIONS_ENABLED ON)
	set(CPP_RTTI_ENABLED ON)
	set(OVERRIDE_CXX_FLAGS OFF)
	set(INTERPROCEDURAL_OPTIMIZATION OFF)
	set(USE_STATIC_MSVC_RUNTIME_LIBRARY OFF)
	# Its warnings, and what is for its own programs only.
	foreach(option ENABLE_ALL_WARNINGS ENABLE_INSTALL ENABLE_OBJECT_STREAM FLOATING_POINT_EXCEPTIONS_ENABLED
			DEBUG_RENDERER_IN_DEBUG_AND_RELEASE PROFILER_IN_DEBUG_AND_RELEASE GENERATE_DEBUG_SYMBOLS JPH_USE_DX12
			JPH_USE_VK JPH_USE_MTL JPH_USE_CPU_COMPUTE)
		set(${option} OFF)
	endforeach()
	FetchContent_MakeAvailable(jolt)
endblock()

# --- sound ---
DeclareDependency(miniaudio # 0.11.26
	https://github.com/mackron/miniaudio/archive/877ea4a7c2601c7b0f2a44e83dfac42e6470fea6.tar.gz
	b142cefa199ec27cfe77c5da7514d4a82fdc208444dd0abef947efeada14b60d NO_BUILD_SCRIPT)

# --- scripts ---
DeclareDependency(lua # 5.4.9
	https://github.com/lua/lua/archive/312b9efaa1061c2c4cad08554dbc1351c3270eef.tar.gz
	037711bab2600009d396dd83df7c64e51eb402447196e71b56ee9d70ae022115 NO_BUILD_SCRIPT)
DeclareDependency(sol2 # 3.5.0
	https://github.com/ThePhD/sol2/archive/c1f95a773c6f8f4fde8ca3efe872e7286afe4444.tar.gz
	f3b7bff03c260c74c74bd55f812f7e174d5c357f576430ffaf12a206462d6356 NO_BUILD_SCRIPT)

# --- tests ---
DeclareDependency(doctest # 2.5.3
	https://github.com/doctest/doctest/archive/2d0a9359a60c51affe2a9bebb1be1dca47868151.tar.gz
	e64542c4ea68e9f381ccf6eae924cfdd652567c87c142d76fe92644fb4608149 NO_BUILD_SCRIPT)

FetchContent_MakeAvailable(vulkan_headers nvrhi glfw imgui entt miniaudio lua sol2 doctest)

# Only the editor links it, so no game contains it.
add_library(imgui STATIC EXCLUDE_FROM_ALL
	${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp ${imgui_SOURCE_DIR}/imgui_tables.cpp
	${imgui_SOURCE_DIR}/imgui_widgets.cpp ${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp
	${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp)
target_include_directories(imgui SYSTEM PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/misc/cpp ${imgui_SOURCE_DIR}/backends)
# The hooks for a test engine tell the tests where everything is by its name, so that they can click it.
target_compile_definitions(imgui PUBLIC IMGUI_ENABLE_TEST_ENGINE IMGUI_DEFINE_MATH_OPERATORS
	IMGUI_DISABLE_OBSOLETE_FUNCTIONS IMGUI_DISABLE_DEMO_WINDOWS IMGUI_DISABLE_DEFAULT_FONT)
target_link_libraries(imgui PUBLIC glfw)
if(MSVC)
	# With /O2, MSVC 14.51 makes code of this file that draws torn outlines.
	set_source_files_properties(${imgui_SOURCE_DIR}/imgui_draw.cpp PROPERTIES COMPILE_OPTIONS "$<$<NOT:$<CONFIG:Debug>>:/Os>")
endif()
set_target_properties(imgui PROPERTIES FOLDER Dependencies)

add_library(entt_headers INTERFACE)
target_include_directories(entt_headers SYSTEM INTERFACE ${entt_SOURCE_DIR}/src)

# Decodes files and speaks to the computer's speakers. Its mixer, its effects and the systems' older interfaces stay out.
add_library(miniaudio STATIC EXCLUDE_FROM_ALL ${miniaudio_SOURCE_DIR}/miniaudio.c)
target_include_directories(miniaudio SYSTEM PUBLIC ${miniaudio_SOURCE_DIR})
target_compile_definitions(miniaudio PUBLIC MA_NO_ENCODING MA_NO_GENERATION MA_NO_ENGINE MA_NO_NODE_GRAPH MA_NO_RESOURCE_MANAGER
	MA_ENABLE_ONLY_SPECIFIC_BACKENDS MA_ENABLE_WASAPI MA_ENABLE_COREAUDIO MA_ENABLE_PULSEAUDIO MA_ENABLE_ALSA MA_ENABLE_NULL)
set_target_properties(miniaudio PROPERTIES FOLDER Dependencies)

# Built as C++, so that an error in a script goes through our own functions like any exception. What could reach the
# computer (io, os, package, debug) is not even built.
set(luaSources lapi lauxlib lbaselib lcode lcorolib lctype ldebug ldo ldump lfunc lgc llex lmathlib lmem lobject lopcodes
	lparser lstate lstring lstrlib ltable ltablib ltm lundump lutf8lib lvm lzio)
list(TRANSFORM luaSources REPLACE "(.+)" "${lua_SOURCE_DIR}/\\1.c")
set_source_files_properties(${luaSources} PROPERTIES LANGUAGE CXX)
add_library(lua STATIC EXCLUDE_FROM_ALL ${luaSources})
target_include_directories(lua SYSTEM PUBLIC ${lua_SOURCE_DIR} ${sol2_SOURCE_DIR}/include)
target_include_directories(lua PUBLIC ${CMAKE_CURRENT_LIST_DIR}/../engine)
target_compile_definitions(lua PUBLIC LUA_USER_H="Engine/Script/LuaSetup.h" SOL_USING_CXX_LUA=1 SOL_ALL_SAFETIES_ON=1
	SOL_PRINT_ERRORS=0)
set_target_properties(lua PROPERTIES FOLDER Dependencies)

add_library(doctest_headers INTERFACE)
target_include_directories(doctest_headers SYSTEM INTERFACE ${doctest_SOURCE_DIR})

# --- the shader compiler: runs while building and in the editor, never shipped with a game ---
set(ENGINE_DXC "" CACHE FILEPATH "A DXC with SPIR-V support to use instead of the pinned one")
if(ENGINE_DXC)
	set(DXC_EXECUTABLE ${ENGINE_DXC})
elseif(CMAKE_HOST_WIN32)
	DeclareDependency(dxc # 1.10.2611
		https://github.com/microsoft/DirectXShaderCompiler/releases/download/v1.10.2611/dxc_2026_11_26.zip
		c3a3a2ae487b80907671eb2b141749a875fe316f50de228d1bf20eb96374f113 NO_BUILD_SCRIPT)
	FetchContent_MakeAvailable(dxc)
	if(CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "ARM64")
		set(DXC_EXECUTABLE ${dxc_SOURCE_DIR}/bin/arm64/dxc.exe)
	else()
		set(DXC_EXECUTABLE ${dxc_SOURCE_DIR}/bin/x64/dxc.exe)
	endif()
elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
	DeclareDependency(dxc # 1.10.2611
		https://github.com/microsoft/DirectXShaderCompiler/releases/download/v1.10.2611/linux_dxc_2026_11_25.x86_x64.tar.gz
		71ee050836a94a9086dd8dfae37c7aa82e7bec55743f4601c3c38d6fb648f005 NO_BUILD_SCRIPT)
	FetchContent_MakeAvailable(dxc)
	set(DXC_EXECUTABLE ${dxc_SOURCE_DIR}/bin/dxc)
else()
	# There is no official macOS build of DXC. The Vulkan SDK contains one.
	find_program(DXC_EXECUTABLE dxc REQUIRED)
endif()
message(STATUS "DXC: ${DXC_EXECUTABLE}")
# The same as a library, for the editor: it compiles shaders that are made in it.
get_filename_component(dxcFolder ${DXC_EXECUTABLE} DIRECTORY)
find_file(DXC_LIBRARY NAMES dxcompiler.dll libdxcompiler.so libdxcompiler.dylib
	PATHS ${dxcFolder} ${dxcFolder}/../lib NO_DEFAULT_PATH)
find_path(DXC_INCLUDE_FOLDER dxcapi.h
	PATHS ${dxcFolder}/../../inc ${dxcFolder}/../include ${dxcFolder}/../include/dxc NO_DEFAULT_PATH)
if(NOT DXC_LIBRARY OR NOT DXC_INCLUDE_FOLDER)
	message(STATUS "There is no library of DXC beside it, so the editor will not be able to compile shaders")
	set(DXC_LIBRARY)
endif()
