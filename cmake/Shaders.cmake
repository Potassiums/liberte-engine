# Shaders are compiled while building and put into the library as arrays of bytes, so a program needs no shader files.
# NVRHI expects each kind of register at an offset of its own in SPIR-V: nvrhi::VulkanBindingOffsets.
set(SHADER_FLAGS -spirv -fspv-target-env=vulkan1.3 -fvk-use-dx-layout -HV 2021 -WX -O3
	-fvk-t-shift 0 0 -fvk-s-shift 128 0 -fvk-b-shift 256 0 -fvk-u-shift 384 0
	-fvk-t-shift 0 1 -fvk-s-shift 128 1 -fvk-b-shift 256 1 -fvk-u-shift 384 1
	-fvk-t-shift 0 2 -fvk-s-shift 128 2 -fvk-b-shift 256 2 -fvk-u-shift 384 2)

# AddShader(target file stage entry): `s_<File><Entry>` in "Shaders/<File><Entry>.h", for sources of the target.
function(AddShader target file stage entry)
	get_filename_component(source ${file} ABSOLUTE)
	get_filename_component(name ${file} NAME_WE)
	get_filename_component(folder ${source} DIRECTORY)
	set(output ${CMAKE_CURRENT_BINARY_DIR}/ShaderHeaders/Shaders/${name}${entry}.h)
	file(GLOB_RECURSE includes CONFIGURE_DEPENDS ${folder}/*.hlsli)
	add_custom_command(OUTPUT ${output}
		COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/ShaderHeaders/Shaders
		COMMAND ${DXC_EXECUTABLE} ${SHADER_FLAGS} -T ${stage}_6_6 -E ${entry} -I ${folder}
			-Fh ${output} -Vn s_${name}${entry} ${source}
		DEPENDS ${source} ${includes}
		COMMENT "Shader ${name} ${entry}"
		VERBATIM)
	target_sources(${target} PRIVATE ${output} ${source})
	set_source_files_properties(${source} PROPERTIES HEADER_FILE_ONLY ON)
	target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/ShaderHeaders)
endfunction()
