# Configures the project in a new folder while the network is out of reach: every library has to come from .deps/, as the
# README promises. tests/CMakeLists.txt passes ENGINE, FOLDER, GENERATOR, PLATFORM and DXC.
foreach(name http_proxy https_proxy all_proxy HTTPS_PROXY ALL_PROXY)
	set(ENV{${name}} http://127.0.0.1:9) # nothing listens there
endforeach()
unset(ENV{no_proxy})
unset(ENV{NO_PROXY})

set(platform)
if(PLATFORM)
	set(platform -A ${PLATFORM})
endif()
file(REMOVE_RECURSE ${FOLDER})
execute_process(COMMAND ${CMAKE_COMMAND} -S ${ENGINE} -B ${FOLDER} -G ${GENERATOR} ${platform} -DENGINE_DXC=${DXC}
	RESULT_VARIABLE result)
file(REMOVE_RECURSE ${FOLDER})
if(NOT result EQUAL 0)
	message(FATAL_ERROR "The project cannot be configured without a network")
endif()
