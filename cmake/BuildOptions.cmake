# Compiler settings. Everything is built with the first half; ApplyProjectOptions adds the strict warnings, which
# only the project's own targets get.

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
		# Its library lies beside the compiler. The programs look for it beside themselves.
		get_filename_component(compilerFolder ${CMAKE_CXX_COMPILER} DIRECTORY)
		file(GLOB sanitizer ${compilerFolder}/clang_rt.asan_dynamic-*.dll)
		file(COPY ${sanitizer} DESTINATION ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/Debug)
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
endfunction()
