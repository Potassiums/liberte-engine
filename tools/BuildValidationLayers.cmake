# Builds the Vulkan validation layers from Khronos' sources into .deps/validation, for machines without the Vulkan SDK.
# Nothing is installed or registered: the tests find the layer through VK_ADD_LAYER_PATH.
#
#   cmake -P tools/BuildValidationLayers.cmake
#
# On Ubuntu the package vulkan-validationlayers does the same.
cmake_minimum_required(VERSION 3.28)

get_filename_component(root ${CMAKE_CURRENT_LIST_DIR}/.. ABSOLUTE)
set(work ${root}/.deps/validation)
if(NOT JOBS)
	set(JOBS 10)
endif()

function(Fetch name repository commit hash)
	set(archive ${root}/.deps/downloads/${name}.tar.gz)
	file(DOWNLOAD https://github.com/KhronosGroup/${repository}/archive/${commit}.tar.gz ${archive}
		EXPECTED_HASH SHA256=${hash})
	if(NOT EXISTS ${work}/source/${name}/CMakeLists.txt)
		file(ARCHIVE_EXTRACT INPUT ${archive} DESTINATION ${work}/unpacked)
		file(MAKE_DIRECTORY ${work}/source)
		file(RENAME ${work}/unpacked/${repository}-${commit} ${work}/source/${name})
	endif()
endfunction()

function(BuildAndInstall name)
	execute_process(COMMAND ${CMAKE_COMMAND} -S ${work}/source/${name} -B ${work}/build/${name}
		-DCMAKE_INSTALL_PREFIX=${work}/install -DCMAKE_PREFIX_PATH=${work}/install
		-DCMAKE_BUILD_TYPE=Release ${ARGN} COMMAND_ERROR_IS_FATAL ANY)
	set(native)
	if(CMAKE_HOST_WIN32)
		set(native -- /p:CL_MPCount=${JOBS} /p:UseMultiToolTask=true /p:EnforceProcessCountAcrossBuilds=true
			/p:MultiProcMaxCount=${JOBS} /verbosity:minimal)
	endif()
	execute_process(COMMAND ${CMAKE_COMMAND} --build ${work}/build/${name} --config Release --parallel ${JOBS}
		--target install ${native} COMMAND_ERROR_IS_FATAL ANY)
endfunction()

# The set that scripts/known_good.json of the layers names for 1.4.352, without what only their tests need.
Fetch(headers Vulkan-Headers 015e25c3c91b70eb1a754d36fb14c4ba6ad9b0b9
	666700236101d288dea8bb080c6f8039467cb1d29ea1e1aae6f93a819f4f9029)
Fetch(utilities Vulkan-Utility-Libraries 28d3b5930a6da0e4f15040679d8b51dda0b29c86
	66a89b8ee9224c179eee6c2751cc799011c86406739d30cfcf0f6efb82646eab)
Fetch(spirv-headers SPIRV-Headers fe44b2002bf7871e2e92fc001bc9f6e09f92194f
	78a19a22810130602110761b7eaa47e49b778ea61bc7b05377c9794f54d2a426)
Fetch(spirv-tools SPIRV-Tools 18b08af19b08515d5a1749adbdb05bc4369a57ed
	3445457d807912b879f526eade9e191235e1bd272ff8e70e7fd8b7e5435e2397)
Fetch(layers Vulkan-ValidationLayers aaf110dd4cd281df184373715d5ae26bd7d0aff3
	47372ea1906d4058cb34a0094749c81ab6f57411ccd9ca2ab94764169acfaa90)

BuildAndInstall(headers)
BuildAndInstall(utilities)
BuildAndInstall(spirv-headers)
BuildAndInstall(spirv-tools -DSPIRV-Headers_SOURCE_DIR=${work}/source/spirv-headers -DSPIRV_SKIP_TESTS=ON
	-DSPIRV_SKIP_EXECUTABLES=ON -DSPIRV_WERROR=OFF)
BuildAndInstall(layers -DBUILD_TESTS=OFF -DBUILD_WERROR=OFF -DUPDATE_DEPS=OFF -DUSE_MIMALLOC=OFF -DUSE_CUSTOM_HASH_MAP=OFF)
message(STATUS "Validation layers: ${work}/install")
