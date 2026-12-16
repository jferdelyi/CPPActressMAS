# Checks that each header of the core compiles alone, as a project outside CPPActressMAS includes it:
# cmake -DCAM_ROOT=<source folder> -DCAM_WORK=<scratch folder> -DCAM_CXX=<C++ compiler> -DCAM_GENERATOR=<generator>
#       -P check_headers.cmake
#
# The project of support/header-check is configured in CAM_WORK with the core as a subproject, and compiles one source
# file per header of src/CPPActressMAS, which includes that header alone; under libc++, without the transitive includes
# of the standard library. A header that does not include what it uses fails to compile, and the check fails with the
# output of the compiler.
cmake_minimum_required(VERSION 3.22)
if (NOT CAM_ROOT OR NOT CAM_WORK OR NOT CAM_CXX OR NOT CAM_GENERATOR)
	message(FATAL_ERROR "usage: cmake -DCAM_ROOT=<source folder> -DCAM_WORK=<scratch folder> -DCAM_CXX=<C++ compiler> "
			"-DCAM_GENERATOR=<generator> -P check_headers.cmake")
endif()
get_filename_component(CAM_ROOT "${CAM_ROOT}" ABSOLUTE)

# Runs a command, stops the check with its output when it fails
function(cam_run p_what)
	execute_process(COMMAND ${ARGN} RESULT_VARIABLE l_result OUTPUT_VARIABLE l_output ERROR_VARIABLE l_error)
	if (NOT l_result EQUAL 0)
		message(FATAL_ERROR "headers: ${p_what} failed (${l_result})\n${l_output}${l_error}")
	endif()
	set(l_output "${l_output}" PARENT_SCOPE)
endfunction()

file(REMOVE_RECURSE "${CAM_WORK}")
cam_run("configure" ${CMAKE_COMMAND} -S "${CMAKE_CURRENT_LIST_DIR}/header-check" -B "${CAM_WORK}" -G "${CAM_GENERATOR}"
		"-DCMAKE_CXX_COMPILER=${CAM_CXX}" -DCMAKE_BUILD_TYPE=Debug "-DCAM_CORE_SOURCE=${CAM_ROOT}"
		-DCAM_BUILD_TESTS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_BENCH=OFF -DCAM_TRANSPORT_MQTT=OFF
		-DCAM_TRANSPORT_ZENOH=OFF -DCAM_TRANSPORT_ACTRESSMAS=OFF -DCAM_ADAPTER_REST=OFF)
string(REGEX MATCH "header check: [0-9]+ headers" l_count "${l_output}")
cam_run("compile each header alone" ${CMAKE_COMMAND} --build "${CAM_WORK}" --config Debug --target header_check)
message(STATUS "headers: ${l_count}, each one compiles alone")
