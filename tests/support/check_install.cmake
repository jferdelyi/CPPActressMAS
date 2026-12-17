# Checks that the core serves a project outside CPPActressMAS, in the three ways such a project takes it:
# cmake -DCAM_ROOT=<source folder> -DCAM_WORK=<scratch folder> -DCAM_CC=<C compiler> -DCAM_CXX=<C++ compiler>
#       -DCAM_GENERATOR=<generator> [-DCAM_CONFIG=<configuration>] [-DCAM_CXX_FLAGS=<flags>]
#       [-DCAM_EXE_LINKER_FLAGS=<flags>] [-DCAM_SHARED_LINKER_FLAGS=<flags>] -P check_install.cmake
#
# The core alone is built in CAM_WORK, static then shared (BUILD_SHARED_LIBS), and installed: its installed headers
# must be those of include/CPPActressMAS, no more (the internal headers of src/CPPActressMAS stay out), no less. The
# project of support/install-consumer finds each installation by find_package(CPPActressMAS), with nlohmann/json and
# tsl/ordered-map installed beside it, is built and run: its agent sends a message to itself and must receive it. Then
# the consumer adds the sources of the core as a subproject (add_subdirectory, as FetchContent does), is built and run,
# and its installation must hold nothing. Each time, a flat include (<Environment.h>), an include through the folder
# of the sources and an include of an internal header must not compile: a subproject installs nothing of the core nor
# of its dependencies. Everything is compiled and linked with the compilers and the flags of the build (a core built
# under a sanitizer is linked by programs built under it too).
cmake_minimum_required(VERSION 3.22)
if (NOT CAM_ROOT OR NOT CAM_WORK OR NOT CAM_CC OR NOT CAM_CXX OR NOT CAM_GENERATOR)
	message(FATAL_ERROR "usage: cmake -DCAM_ROOT=<source folder> -DCAM_WORK=<scratch folder> -DCAM_CC=<C compiler> "
			"-DCAM_CXX=<C++ compiler> -DCAM_GENERATOR=<generator> [-DCAM_CONFIG=<configuration>] "
			"[-DCAM_CXX_FLAGS=<flags>] [-DCAM_EXE_LINKER_FLAGS=<flags>] [-DCAM_SHARED_LINKER_FLAGS=<flags>] "
			"-P check_install.cmake")
endif()
get_filename_component(CAM_ROOT "${CAM_ROOT}" ABSOLUTE)
if (NOT CAM_CONFIG)
	set(CAM_CONFIG Debug)
endif()
set(l_consumer "${CMAKE_CURRENT_LIST_DIR}/install-consumer")
# The options of every configuration: the generator, the compilers, the configuration, the flags of the build
set(l_configure -G "${CAM_GENERATOR}" "-DCMAKE_C_COMPILER=${CAM_CC}" "-DCMAKE_CXX_COMPILER=${CAM_CXX}"
		"-DCMAKE_BUILD_TYPE=${CAM_CONFIG}" "-DCMAKE_CXX_FLAGS=${CAM_CXX_FLAGS}"
		"-DCMAKE_EXE_LINKER_FLAGS=${CAM_EXE_LINKER_FLAGS}" "-DCMAKE_SHARED_LINKER_FLAGS=${CAM_SHARED_LINKER_FLAGS}")

# Runs a command, stops the check with its output when it fails
function(cam_run p_what)
	execute_process(COMMAND ${ARGN} RESULT_VARIABLE l_result OUTPUT_VARIABLE l_output ERROR_VARIABLE l_error)
	if (NOT l_result EQUAL 0)
		message(FATAL_ERROR "install: ${p_what} failed (${l_result})\n${l_output}${l_error}")
	endif()
endfunction()

# Builds the consumer in p_build with the options that follow, then runs it; under Windows, p_path is prepended to
# PATH, where the program finds a DLL
function(cam_consumer p_what p_build p_path)
	cam_run("configure the consumer (${p_what})" ${CMAKE_COMMAND} -S "${l_consumer}" -B "${p_build}" ${l_configure}
			${ARGN})
	cam_run("build the consumer (${p_what})" ${CMAKE_COMMAND} --build "${p_build}" --config ${CAM_CONFIG})
	file(GLOB_RECURSE l_programs "${p_build}/install_consumer" "${p_build}/install_consumer.exe")
	if (NOT l_programs)
		message(FATAL_ERROR "install: the consumer (${p_what}) was not built")
	endif()
	list(GET l_programs 0 l_program)
	if (WIN32)
		cam_run("run the consumer (${p_what})" ${CMAKE_COMMAND} -E env --modify "PATH=path_list_prepend:${p_path}"
				"${l_program}")
	else()
		cam_run("run the consumer (${p_what})" "${l_program}")
	endif()
	# The headers are reached as <CPPActressMAS/...> only: a flat include, one through the folder of the sources, or one
	# of an internal header, must find no file
	foreach (l_name IN ITEMS flat_header source_folder private_header)
		execute_process(COMMAND ${CMAKE_COMMAND} --build "${p_build}" --config ${CAM_CONFIG} --target forbidden_${l_name}
				RESULT_VARIABLE l_result OUTPUT_VARIABLE l_output ERROR_VARIABLE l_error)
		if (l_result EQUAL 0)
			message(FATAL_ERROR "install: forbidden_${l_name}.cpp compiles against the core (${p_what})")
		endif()
		if (NOT "${l_output}${l_error}" MATCHES "file not found|No such file or directory|Cannot open include file")
			message(FATAL_ERROR "install: forbidden_${l_name}.cpp failed for another reason than a missing header "
					"(${p_what})\n${l_output}${l_error}")
		endif()
	endforeach()
endfunction()

file(REMOVE_RECURSE "${CAM_WORK}")

# Installed, static then shared
foreach (l_kind STATIC SHARED)
	set(l_shared OFF)
	if (l_kind STREQUAL "SHARED")
		set(l_shared ON)
	endif()
	set(l_core "${CAM_WORK}/core-${l_kind}")
	set(l_prefix "${CAM_WORK}/prefix-${l_kind}")
	cam_run("configure the ${l_kind} core" ${CMAKE_COMMAND} -S "${CAM_ROOT}" -B "${l_core}" ${l_configure}
			-DBUILD_SHARED_LIBS=${l_shared} -DCAM_INSTALL=ON -DCAM_BUILD_TESTS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_BENCH=OFF
			-DCAM_TRANSPORT_MQTT=OFF -DCAM_TRANSPORT_ZENOH=OFF -DCAM_TRANSPORT_ACTRESSMAS=OFF -DCAM_ADAPTER_REST=OFF)
	cam_run("build the ${l_kind} core" ${CMAKE_COMMAND} --build "${l_core}" --config ${CAM_CONFIG})
	cam_run("install the ${l_kind} core" ${CMAKE_COMMAND} --install "${l_core}" --prefix "${l_prefix}"
			--config ${CAM_CONFIG})
	# The package exports the library as it was built
	file(GLOB_RECURSE l_target_files "${l_prefix}/*/CPPActressMASTargets.cmake")
	if (NOT l_target_files)
		message(FATAL_ERROR "install: no CPPActressMASTargets.cmake under ${l_prefix}")
	endif()
	list(GET l_target_files 0 l_target_file)
	file(READ "${l_target_file}" l_targets_text)
	if (NOT l_targets_text MATCHES "add_library\\(CPPActressMAS::CPPActressMAS ${l_kind} IMPORTED\\)")
		message(FATAL_ERROR "install: the package does not export CPPActressMAS::CPPActressMAS as a ${l_kind} library")
	endif()
	# Its headers are included as <CPPActressMAS/...>: the package exports the include folder alone, which the consumer
	# cannot tell by itself (nlohmann/json and tsl/ordered-map export the same folder)
	if (NOT l_targets_text MATCHES "INTERFACE_INCLUDE_DIRECTORIES \"\\\${_IMPORT_PREFIX}/include\"")
		message(FATAL_ERROR "install: the package does not export <prefix>/include as the include folder of the core")
	endif()
	if (NOT EXISTS "${l_prefix}/include/CPPActressMAS/Environment.h")
		message(FATAL_ERROR "install: no include/CPPActressMAS/Environment.h under ${l_prefix}")
	endif()
	# The installed headers are the public ones, those of include/CPPActressMAS
	file(GLOB_RECURSE l_installed_headers RELATIVE "${l_prefix}/include/CPPActressMAS"
			"${l_prefix}/include/CPPActressMAS/*")
	file(GLOB_RECURSE l_public_headers RELATIVE "${CAM_ROOT}/include/CPPActressMAS" "${CAM_ROOT}/include/CPPActressMAS/*.h"
			"${CAM_ROOT}/include/CPPActressMAS/*.hpp" "${CAM_ROOT}/include/CPPActressMAS/*.proto")
	set(l_extra ${l_installed_headers})
	list(REMOVE_ITEM l_extra ${l_public_headers})
	set(l_missing ${l_public_headers})
	list(REMOVE_ITEM l_missing ${l_installed_headers})
	if (l_extra OR l_missing OR NOT l_public_headers)
		list(JOIN l_extra ", " l_extra)
		list(JOIN l_missing ", " l_missing)
		message(FATAL_ERROR "install: the installed headers are not those of include/CPPActressMAS (${l_kind} core); "
				"installed but not public: ${l_extra}; public but not installed: ${l_missing}")
	endif()
	cam_consumer("${l_kind} core installed" "${CAM_WORK}/consumer-${l_kind}" "${l_prefix}/bin"
			"-DCMAKE_PREFIX_PATH=${l_prefix}")
endforeach()

# A subproject: built and run, and nothing to install
cam_consumer("core as a subproject" "${CAM_WORK}/consumer-subproject" "${CAM_WORK}/consumer-subproject"
		"-DCAM_CORE_SOURCE=${CAM_ROOT}")
cam_run("install the consumer of the subproject" ${CMAKE_COMMAND} --install "${CAM_WORK}/consumer-subproject"
		--prefix "${CAM_WORK}/prefix-subproject" --config ${CAM_CONFIG})
file(GLOB_RECURSE l_installed "${CAM_WORK}/prefix-subproject/*")
if (l_installed)
	list(JOIN l_installed "\n" l_report)
	message(FATAL_ERROR "install: a project that adds the core as a subproject installs files of it:\n${l_report}")
endif()

message(STATUS "install: the static and the shared core installed, and the core as a subproject, serve a project "
		"outside CPPActressMAS")
