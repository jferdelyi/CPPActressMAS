# Checks the layout of the core and that each of its headers compiles alone, as a project outside CPPActressMAS
# includes it:
# cmake -DCAM_ROOT=<source folder> -DCAM_WORK=<scratch folder> -DCAM_CC=<C compiler> -DCAM_CXX=<C++ compiler>
#       -DCAM_GENERATOR=<generator> -P check_headers.cmake
#
# The layout: include/CPPActressMAS holds the public headers only (and the envelope schema, and the READMEs of its
# folders), src/CPPActressMAS the sources and the internal headers, and no header is in both (one would hide the other).
# Then the project of support/header-check is configured in CAM_WORK with the compilers of the build and the core as a
# subproject, and compiles one source file per header, which includes that header alone: a public header with the
# public include folder only (one that includes an internal header fails), an internal header with the folder of the
# sources too; under libc++, without the transitive includes of the standard library. A header that does not include
# what it uses fails to compile, and the check fails with the output of the compiler.
cmake_minimum_required(VERSION 3.22)
if (NOT CAM_ROOT OR NOT CAM_WORK OR NOT CAM_CC OR NOT CAM_CXX OR NOT CAM_GENERATOR)
	message(FATAL_ERROR "usage: cmake -DCAM_ROOT=<source folder> -DCAM_WORK=<scratch folder> -DCAM_CC=<C compiler> "
			"-DCAM_CXX=<C++ compiler> -DCAM_GENERATOR=<generator> -P check_headers.cmake")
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

# The layout of the two trees
set(l_public "${CAM_ROOT}/include/CPPActressMAS")
set(l_private "${CAM_ROOT}/src/CPPActressMAS")
if (NOT IS_DIRECTORY "${l_public}" OR NOT IS_DIRECTORY "${l_private}")
	message(FATAL_ERROR "headers: the core is not split into include/CPPActressMAS and src/CPPActressMAS")
endif()
set(l_misplaced)
file(GLOB_RECURSE l_files RELATIVE "${l_public}" "${l_public}/*")
foreach (l_file IN LISTS l_files)
	if (l_file MATCHES "(^|/)\\.")
		continue()  # a hidden file (.DS_Store of the Finder), never installed
	elseif (NOT l_file MATCHES "\\.(h|hpp|proto)$|(^|/)README\\.md$")
		list(APPEND l_misplaced "include/CPPActressMAS/${l_file}: not a header")
	elseif (l_file MATCHES "\\.(h|hpp)$" AND EXISTS "${l_private}/${l_file}")
		list(APPEND l_misplaced "${l_file}: in include/CPPActressMAS and in src/CPPActressMAS")
	endif()
endforeach()
if (l_misplaced)
	list(JOIN l_misplaced "\n" l_report)
	message(FATAL_ERROR "headers: the layout of the core is wrong:\n${l_report}")
endif()

file(REMOVE_RECURSE "${CAM_WORK}")
cam_run("configure" ${CMAKE_COMMAND} -S "${CMAKE_CURRENT_LIST_DIR}/header-check" -B "${CAM_WORK}" -G "${CAM_GENERATOR}"
		"-DCMAKE_C_COMPILER=${CAM_CC}" "-DCMAKE_CXX_COMPILER=${CAM_CXX}" -DCMAKE_BUILD_TYPE=Debug
		"-DCAM_CORE_SOURCE=${CAM_ROOT}" -DCAM_BUILD_TESTS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_BENCH=OFF
		-DCAM_TRANSPORT_MQTT=OFF -DCAM_TRANSPORT_ZENOH=OFF -DCAM_TRANSPORT_ACTRESSMAS=OFF -DCAM_ADAPTER_REST=OFF)
string(REGEX MATCH "header check: [0-9]+ headers in include" l_public_count "${l_output}")
string(REGEX MATCH "header check: [0-9]+ headers in src" l_private_count "${l_output}")
string(REGEX MATCH "[0-9]+" l_public_count "${l_public_count}")
string(REGEX MATCH "[0-9]+" l_private_count "${l_private_count}")
cam_run("compile each public header alone" ${CMAKE_COMMAND} --build "${CAM_WORK}" --config Debug --target header_check)
cam_run("compile each internal header alone" ${CMAKE_COMMAND} --build "${CAM_WORK}" --config Debug
		--target header_check_internal)
message(STATUS "headers: ${l_public_count} public and ${l_private_count} internal headers, each one compiles alone")
