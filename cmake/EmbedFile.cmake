# EmbedFile(target file name): makes "Embedded/<name>.h", which has the bytes of a file as Embedded::s_<name>. A program that
# has them inside needs no files beside it.
function(EmbedFile target file name)
	get_filename_component(file ${file} ABSOLUTE)
	set(header ${CMAKE_CURRENT_BINARY_DIR}/Embedded/Embedded/${name}.h)
	add_custom_command(OUTPUT ${header}
		COMMAND ${CMAKE_COMMAND} -DFILE=${file} -DNAME=${name} -DHEADER=${header} -P ${CMAKE_CURRENT_FUNCTION_LIST_FILE}
		DEPENDS ${file} ${CMAKE_CURRENT_FUNCTION_LIST_FILE} VERBATIM)
	target_sources(${target} PRIVATE ${header})
	target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/Embedded)
endfunction()

if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
	file(READ ${FILE} bytes HEX)
	string(LENGTH ${bytes} length)
	math(EXPR length "${length} / 2")
	string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${bytes}")
	string(REPEAT "[^\n]" 160 line)
	string(REGEX REPLACE "(${line})" "\\1\n" bytes "${bytes}")
	file(WRITE ${HEADER} "#pragma once\n\nnamespace Embedded\n{\ninline constexpr unsigned char s_${NAME}[${length}] = {\n${bytes}};\n}\n")
endif()
