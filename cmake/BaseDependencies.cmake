# The third-party code that engine_base needs, so that a plugin's own project can fetch it without the rest, and how all of it
# is fetched. Archives are kept in the engine's .deps/, so another build folder or a cleaned one does not download them again.
include(FetchContent)

get_filename_component(DEPENDENCY_DOWNLOADS ${CMAKE_CURRENT_LIST_DIR}/../.deps/downloads ABSOLUTE)
file(MAKE_DIRECTORY ${DEPENDENCY_DOWNLOADS})

# Pass NO_BUILD_SCRIPT for a library whose own CMake files are not used, SCRIPT_IN for one that has them in a subfolder.
function(DeclareDependency name url hash)
	cmake_parse_arguments(PARSE_ARGV 3 arg "NO_BUILD_SCRIPT" "SCRIPT_IN" "")
	set(extra)
	if(arg_NO_BUILD_SCRIPT)
		set(extra SOURCE_SUBDIR not-used)
	elseif(arg_SCRIPT_IN)
		set(extra SOURCE_SUBDIR ${arg_SCRIPT_IN})
	endif()
	# FetchContent would keep the archive in the build folder, whatever DOWNLOAD_DIR says. This does nothing when the file is
	# there with this checksum. The lock is for two build folders that are configured at the same time.
	string(REGEX MATCH "\\.(zip|tar\\.gz)$" extension ${url})
	set(archive ${DEPENDENCY_DOWNLOADS}/${name}${extension})
	file(LOCK ${DEPENDENCY_DOWNLOADS} DIRECTORY GUARD FUNCTION)
	file(DOWNLOAD ${url} ${archive} EXPECTED_HASH SHA256=${hash})
	FetchContent_Declare(${name} URL ${archive} URL_HASH SHA256=${hash} SYSTEM EXCLUDE_FROM_ALL ${extra})
endfunction()

# --- math ---
DeclareDependency(glm # 1.0.3
	https://github.com/g-truc/glm/archive/8d1fd52e5ab5590e2c81768ace50c72bae28f2ed.tar.gz
	36eefbae41503e6822e8d9e1b4cc85c6a6621f17676f6258aaf0a64c2de0a09c)

# --- JPEG pictures ---
DeclareDependency(stb # stb_image 2.34; main, 11 December 2026
	https://github.com/nothings/stb/archive/21866938dc8288aec83f31bb02e655a0d3847cd7.tar.gz
	53acae7521c3456309e5ca44a738819040e2c458b1a8e808d2950abbea5e146c NO_BUILD_SCRIPT)

FetchContent_MakeAvailable(glm stb)

# One set of conventions for the whole project, wherever glm is included: depth 0 to 1, angles in radians.
target_compile_definitions(glm INTERFACE GLM_FORCE_DEPTH_ZERO_TO_ONE GLM_FORCE_RADIANS GLM_FORCE_EXPLICIT_CTOR)

add_library(stb_headers INTERFACE)
target_include_directories(stb_headers SYSTEM INTERFACE ${stb_SOURCE_DIR})
