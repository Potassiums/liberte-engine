# Plugins that only the tests load.
set(testPlugins ${CMAKE_BINARY_DIR}/TestPlugins)
AddEnginePlugin(Example FOLDER ${testPlugins}/Example MANIFEST Example/Plugin.json RUNTIME Example/Runtime.cpp
	Example/Buoys.h EDITOR Example/Editor.cpp Example/Buoys.h)
AddEnginePlugin(Faulty FOLDER ${testPlugins}/Faulty MANIFEST Faulty/Plugin.json RUNTIME Faulty/Runtime.cpp Faulty/Fault.h
	EDITOR Faulty/Editor.cpp Faulty/Fault.h)
AddEnginePlugin(Stranger FOLDER ${testPlugins}/Stranger MANIFEST Stranger/Plugin.json RUNTIME Stranger/Runtime.cpp)
add_dependencies(UnitTests ExampleRuntime ExampleEditor FaultyRuntime FaultyEditor StrangerRuntime)
target_compile_definitions(UnitTests PRIVATE TEST_PLUGINS="${testPlugins}")

add_test(NAME Plugins.BuildOutside COMMAND ${CMAKE_COMMAND} -DENGINE=${CMAKE_SOURCE_DIR}
	-DFOLDER=${CMAKE_BINARY_DIR}/OutsidePlugin-$<CONFIG> -DGENERATOR=${CMAKE_GENERATOR}
	-DPLATFORM=${CMAKE_GENERATOR_PLATFORM} -DCONFIG=$<CONFIG> -DASAN=${ENGINE_ASAN}
	-DKEY=${CMAKE_BINARY_DIR}/PluginKey/Engine/PluginApi/Key.h -P ${CMAKE_CURRENT_SOURCE_DIR}/BuildOutside.cmake)
set_tests_properties(Plugins.BuildOutside PROPERTIES TIMEOUT 300 PROCESSORS 4)
