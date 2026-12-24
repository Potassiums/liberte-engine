# Brings the project's own C++ into the shape .clang-format describes, or checks that it is.
#
#   cmake -P tools/Format.cmake
#   cmake -DCHECK=ON -P tools/Format.cmake
cmake_minimum_required(VERSION 3.28)

get_filename_component(root ${CMAKE_CURRENT_LIST_DIR}/.. ABSOLUTE)
file(GLOB studio "$ENV{ProgramFiles}/Microsoft Visual Studio/*/*/VC/Tools/Llvm/x64/bin")
find_program(CLANG_FORMAT NAMES clang-format clang-format-20 clang-format-19 HINTS ${studio} REQUIRED)
file(GLOB_RECURSE files ${root}/engine/*.cpp ${root}/engine/*.h ${root}/editor/*.cpp ${root}/editor/*.h
	${root}/runtime/*.cpp ${root}/runtime/*.h ${root}/tests/*.cpp ${root}/tests/*.h)
# Generated, and one line for each picture.
list(FILTER files EXCLUDE REGEX "PngSamples\\.h$")
if(CHECK)
	set(mode --dry-run --Werror)
else()
	set(mode -i)
endif()
# Their names in a file, because a command line on Windows may not have more than 32767 characters.
set(list ${root}/build/FormatFiles.txt)
string(REPLACE ";" "\n" files "${files}")
file(WRITE ${list} "${files}\n")
execute_process(COMMAND ${CLANG_FORMAT} ${mode} --files=${list} RESULT_VARIABLE result)
if(result)
	message(FATAL_ERROR "Not formatted. Run: cmake -P tools/Format.cmake")
endif()
