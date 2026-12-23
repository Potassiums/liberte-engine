# Writes the header with the key of the headers plugins are built with. PluginApi.cmake passes ROOT, OUTPUT and HEADERS.
set(all)
list(SORT HEADERS)
foreach(header ${HEADERS})
	file(READ ${header} text)
	string(REPLACE "\r\n" "\n" text "${text}") # a checkout may have either
	# A header that includes one that is not in the list would let plugins see what the key says nothing about.
	string(REGEX MATCHALL "#include \"(Engine|Editor)/[^\"]+\"" includes "${text}")
	foreach(include ${includes})
		string(REGEX REPLACE "#include \"(.*)\"" "\\1" include ${include})
		if(NOT include STREQUAL "Engine/PluginApi/Key.h" AND NOT "${ROOT}/engine/${include}" IN_LIST HEADERS AND
			NOT "${ROOT}/editor/${include}" IN_LIST HEADERS)
			message(FATAL_ERROR "${header} is for plugins, so it cannot include ${include}, which is not "
				"(cmake/PluginApi.cmake has the list)")
		endif()
	endforeach()
	string(SHA256 hash "${text}")
	file(RELATIVE_PATH name ${ROOT} ${header})
	string(APPEND all "${name} ${hash}\n")
endforeach()
string(SHA256 key "${all}")
string(SUBSTRING ${key} 0 16 key)
file(CONFIGURE OUTPUT ${OUTPUT} CONTENT "#pragma once\n#define ENGINE_PLUGIN_KEY \"${key}\"\n" @ONLY)
