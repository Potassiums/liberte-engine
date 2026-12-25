# Compiler settings. Everything is built with the first half; ApplyProjectOptions adds what only the project's own targets
# get: the strict warnings, and for programs the sanitizer's DLL.

if(MSVC)
	add_compile_options(/utf-8 /Zc:__cplusplus /MP)
	add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
	# Compilers and MSBuild share one budget of processes instead of multiplying theirs.
	list(APPEND CMAKE_VS_GLOBALS "UseMultiToolTask=true" "EnforceProcessCountAcrossBuilds=true")
endif()

if(ENGINE_ASAN)
	if(MSVC)
		add_compile_options(/fsanitize=address)
		# The sanitizer supports neither of these.
		add_link_options(/INCREMENTAL:NO)
		string(REPLACE "/RTC1" "" CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG}")
		string(REPLACE "/RTC1" "" CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG}")
		# With it functions take twice as much of the stack, and what may go down a hundred levels (Formula.cpp) no longer
		# fits into the usual megabyte. All other builds keep that.
		add_link_options(/STACK:4194304)
		# Its DLL lies beside the compiler, where only a Visual Studio prompt finds it. Each program gets a copy beside
		# itself when it is built (below). It has to be the one of this very compiler, so there is no search elsewhere.
		get_filename_component(compilerFolder ${CMAKE_CXX_COMPILER} DIRECTORY)
		file(GLOB ENGINE_ASAN_LIBRARY ${compilerFolder}/clang_rt.asan_dynamic-*.dll)
		if(NOT ENGINE_ASAN_LIBRARY)
			message(FATAL_ERROR "AddressSanitizer's DLL (clang_rt.asan_dynamic-*.dll) is not in ${compilerFolder}. "
				"Add \"C++ AddressSanitizer\" in the Visual Studio Installer.")
		endif()
	else()
		add_compile_options(-fsanitize=address -fno-omit-frame-pointer)
		add_link_options(-fsanitize=address)
	endif()
endif()

if(ENGINE_UBSAN)
	if(MSVC)
		message(FATAL_ERROR "MSVC has no UndefinedBehaviorSanitizer. Use GCC or Clang.")
	endif()
	add_compile_options(-fsanitize=undefined -fno-sanitize-recover=undefined)
	add_link_options(-fsanitize=undefined)
endif()

function(ApplyProjectOptions target)
	if(MSVC)
		target_compile_options(${target} PRIVATE /W4 /permissive- $<$<BOOL:${ENGINE_WARNINGS_AS_ERRORS}>:/WX>)
	else()
		target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic $<$<BOOL:${ENGINE_WARNINGS_AS_ERRORS}>:-Werror>)
	endif()
	get_target_property(type ${target} TYPE)
	if(type STREQUAL "EXECUTABLE" AND ENGINE_ASAN_LIBRARY)
		add_custom_command(TARGET ${target} POST_BUILD
			COMMAND ${CMAKE_COMMAND} -E copy_if_different ${ENGINE_ASAN_LIBRARY} $<TARGET_FILE_DIR:${target}> VERBATIM)
	endif()
endfunction()
