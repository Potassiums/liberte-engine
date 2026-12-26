# The editor: a program on top of the engine. Nothing in engine/ or runtime/ may include or link anything from here.
# All of it but the start is a library, so that the tests can run it without a window.
file(GLOB_RECURSE sources CONFIGURE_DEPENDS Editor/*.cpp Editor/*.h)
list(REMOVE_ITEM sources ${CMAKE_CURRENT_SOURCE_DIR}/Editor/Main.cpp)
add_library(editor_core STATIC ${sources})
ApplyProjectOptions(editor_core)
target_include_directories(editor_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(editor_core PUBLIC engine editor_plugin_api PRIVATE imgui $<$<BOOL:${WIN32}>:ws2_32> $<$<BOOL:${WIN32}>:dwmapi> $<$<BOOL:${WIN32}>:shlwapi>)
AddShader(editor_core Editor/Window/Shaders/Interface.hlsl vs VertexMain)
AddShader(editor_core Editor/Window/Shaders/Interface.hlsl ps PixelMain)
EmbedFile(editor_core ${PROJECT_SOURCE_DIR}/engine/Fonts/Inter-Regular.ttf InterRegular)
EmbedFile(editor_core ${PROJECT_SOURCE_DIR}/engine/Fonts/Inter-Medium.ttf InterMedium)
EmbedFile(editor_core ${PROJECT_SOURCE_DIR}/engine/Fonts/Inter-SemiBold.ttf InterSemiBold)
# Shaders that are made in the editor are compiled there, with the sources, the options and the compiler of the engine's.
set(shaders ${PROJECT_SOURCE_DIR}/engine/Engine/Render/Shaders)
foreach(name Common SharedTypes Scene Surface Lighting ShownSurface)
	EmbedFile(editor_core ${shaders}/${name}.hlsli ${name})
endforeach()
EmbedFile(editor_core ${shaders}/Graph.hlsli GraphParts)
EmbedFile(editor_core ${shaders}/Graph.hlsl Graph)
EmbedFile(editor_core ${shaders}/NodePicture.hlsl NodePicture)
if(DXC_LIBRARY)
	list(JOIN SHADER_FLAGS " " flags)
	set_source_files_properties(Editor/ShaderGraph/ShaderCompiler.cpp PROPERTIES
		COMPILE_DEFINITIONS "HAS_DXC_LIBRARY;ENGINE_SHADER_FLAGS=\"${flags}\"")
	target_include_directories(editor_core SYSTEM PRIVATE ${DXC_INCLUDE_FOLDER})
endif()
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} FILES ${sources})

add_executable(editor Editor/Main.cpp)
if(WIN32)
	target_sources(editor PRIVATE Editor/Editor.manifest Editor/Editor.rc)
endif()
ApplyProjectOptions(editor)
target_link_libraries(editor PRIVATE editor_core)
if(DXC_LIBRARY)
	add_custom_command(TARGET editor POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy_if_different ${DXC_LIBRARY} $<TARGET_FILE_DIR:editor> VERBATIM)
endif()

# Pictures and starters that lie beside the program, in Resources, because they are too large to be built into it. A target of
# its own, so that a changed picture is copied also when the program itself is not linked again.
add_custom_target(editor_resources
	COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different ${CMAKE_CURRENT_SOURCE_DIR}/Resources
		$<TARGET_FILE_DIR:editor>/Resources
	COMMENT "Copying the editor's resources" VERBATIM)
add_dependencies(editor editor_resources)
