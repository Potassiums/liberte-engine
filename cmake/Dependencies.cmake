# Third-party code, each pinned to a commit and a checksum. Licences: THIRD_PARTY.md, which lists the same set.
# Archives are kept in .deps/, so another build folder or a cleaned one does not download them again.
include(FetchContent)

set(DEPENDENCY_DOWNLOADS ${CMAKE_SOURCE_DIR}/.deps/downloads)
file(MAKE_DIRECTORY ${DEPENDENCY_DOWNLOADS})

# Pass NO_BUILD_SCRIPT for a library whose own CMake files are not used.
function(DeclareDependency name url hash)
	cmake_parse_arguments(PARSE_ARGV 3 arg "NO_BUILD_SCRIPT" "" "")
	set(extra)
	if(arg_NO_BUILD_SCRIPT)
		set(extra SOURCE_SUBDIR not-used)
	endif()
	# FetchContent would keep the archive in the build folder, whatever DOWNLOAD_DIR says. This does nothing when the file is
	# there with this checksum. The lock is for two build folders that are configured at the same time.
	string(REGEX MATCH "\\.(zip|tar\\.gz)$" extension ${url})
	set(archive ${DEPENDENCY_DOWNLOADS}/${name}${extension})
	file(LOCK ${DEPENDENCY_DOWNLOADS} DIRECTORY GUARD FUNCTION)
	file(DOWNLOAD ${url} ${archive} EXPECTED_HASH SHA256=${hash})
	FetchContent_Declare(${name} URL ${archive} URL_HASH SHA256=${hash} SYSTEM EXCLUDE_FROM_ALL ${extra})
endfunction()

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

# --- math ---
DeclareDependency(glm # 1.0.3
	https://github.com/g-truc/glm/archive/8d1fd52e5ab5590e2c81768ace50c72bae28f2ed.tar.gz
	36eefbae41503e6822e8d9e1b4cc85c6a6621f17676f6258aaf0a64c2de0a09c)

# --- entities ---
DeclareDependency(entt # 4.0.0
	https://github.com/skypjack/entt/archive/85c6bba014049b5de8fad49d25424df2f1f6a8c1.tar.gz
	1160aaa50e9f28dc0e250079d6bc507e1566a9ee6db5f4f968a29d357ef17a00 NO_BUILD_SCRIPT)

# --- JPEG pictures ---
DeclareDependency(stb # stb_image 2.34; main, 11 December 2026
	https://github.com/nothings/stb/archive/21866938dc8288aec83f31bb02e655a0d3847cd7.tar.gz
	53acae7521c3456309e5ca44a738819040e2c458b1a8e808d2950abbea5e146c NO_BUILD_SCRIPT)

# --- tests ---
DeclareDependency(doctest # 2.5.3
	https://github.com/doctest/doctest/archive/2d0a9359a60c51affe2a9bebb1be1dca47868151.tar.gz
	e64542c4ea68e9f381ccf6eae924cfdd652567c87c142d76fe92644fb4608149 NO_BUILD_SCRIPT)

FetchContent_MakeAvailable(vulkan_headers nvrhi glfw glm entt stb doctest)

# One set of conventions for the whole project, wherever glm is included: depth 0 to 1, angles in radians.
target_compile_definitions(glm INTERFACE GLM_FORCE_DEPTH_ZERO_TO_ONE GLM_FORCE_RADIANS GLM_FORCE_EXPLICIT_CTOR)

add_library(entt_headers INTERFACE)
target_include_directories(entt_headers SYSTEM INTERFACE ${entt_SOURCE_DIR}/src)

add_library(stb_headers INTERFACE)
target_include_directories(stb_headers SYSTEM INTERFACE ${stb_SOURCE_DIR})

add_library(doctest_headers INTERFACE)
target_include_directories(doctest_headers SYSTEM INTERFACE ${doctest_SOURCE_DIR})

# --- the shader compiler: a program that runs while building, never shipped with a game ---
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
