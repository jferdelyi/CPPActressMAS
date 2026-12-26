# Checks that mimalloc stays an option, without building nor downloading anything:
# cmake -DCAM_ROOT=<source folder> -DCAM_WORK=<scratch folder> -DCAM_CC=<C compiler> -DCAM_CXX=<C++ compiler>
#       -DCAM_GENERATOR=<generator> -P check_mimalloc.cmake
#
# The project is configured in CAM_WORK with its examples and its benchmarks. Without CAM_MIMALLOC, no file of the build
# folder names mimalloc, the entry of the option in the cache aside: no program links it, nothing was fetched. With it, a
# build under a sanitizer is refused, whether CAM_SANITIZER or the flags say so, and so is any build on a system other
# than macOS and Linux. The path of CAM_WORK, which the files of the build folder repeat, must not name mimalloc.
cmake_minimum_required(VERSION 3.22)
if (NOT CAM_ROOT OR NOT CAM_WORK OR NOT CAM_CC OR NOT CAM_CXX OR NOT CAM_GENERATOR)
	message(FATAL_ERROR "usage: cmake -DCAM_ROOT=<source folder> -DCAM_WORK=<scratch folder> -DCAM_CC=<C compiler> "
			"-DCAM_CXX=<C++ compiler> -DCAM_GENERATOR=<generator> -P check_mimalloc.cmake")
endif()
get_filename_component(CAM_ROOT "${CAM_ROOT}" ABSOLUTE)
get_filename_component(CAM_WORK "${CAM_WORK}" ABSOLUTE)

# Configures the project in p_folder with the options that follow; p_result and p_output receive the exit code and
# what CMake wrote
function(cam_configure p_folder p_result p_output)
	file(REMOVE_RECURSE "${p_folder}")
	execute_process(COMMAND ${CMAKE_COMMAND} -S "${CAM_ROOT}" -B "${p_folder}" -G "${CAM_GENERATOR}"
			"-DCMAKE_C_COMPILER=${CAM_CC}" "-DCMAKE_CXX_COMPILER=${CAM_CXX}" -DCAM_BUILD_TESTS=OFF -DBUILD_EXAMPLES=ON
			-DCAM_EXAMPLES_GUI=OFF -DBUILD_BENCH=ON ${ARGN}
			RESULT_VARIABLE l_result OUTPUT_VARIABLE l_text ERROR_VARIABLE l_error)
	set(${p_result} "${l_result}" PARENT_SCOPE)
	# One line: CMake wraps the text of an error
	string(REGEX REPLACE "[ \r\n]+" " " l_text "${l_text}${l_error}")
	set(${p_output} "${l_text}" PARENT_SCOPE)
endfunction()

set(l_failures)

# Without the option
cam_configure("${CAM_WORK}/without" l_result l_text)
if (NOT l_result EQUAL 0)
	message(FATAL_ERROR "mimalloc: the configuration without it failed\n${l_text}")
endif()
file(GLOB_RECURSE l_files "${CAM_WORK}/without/*")
list(LENGTH l_files l_count)
foreach (l_file IN LISTS l_files)
	file(RELATIVE_PATH l_shown "${CAM_WORK}/without" "${l_file}")
	file(READ "${l_file}" l_text)
	# The folder of the project may have any name
	string(REPLACE "${CAM_ROOT}" "" l_text "${l_text}")
	if (l_shown STREQUAL "CMakeCache.txt")
		# The entry of the option, and its description, which CMake cuts into several lines
		string(REGEX REPLACE "\n//[^\n]*" "" l_text "${l_text}")
		string(REPLACE "\nCAM_MIMALLOC:BOOL=OFF\n" "\n" l_text "${l_text}")
	endif()
	if ("${l_shown}${l_text}" MATCHES "[^\n]*(mimalloc|MIMALLOC)[^\n]*")
		list(APPEND l_failures "without the option, ${l_shown} names mimalloc: ${CMAKE_MATCH_0}")
	endif()
endforeach()
if (l_count LESS 20)
	list(APPEND l_failures "without the option, ${l_count} files only in the build folder: nothing was checked")
endif()

# What must be refused, with the words the user reads
function(cam_refused p_name p_words)
	cam_configure("${CAM_WORK}/${p_name}" l_result l_text -DCAM_MIMALLOC=ON ${ARGN})
	string(FIND "${l_text}" "${p_words}" l_at)
	if (l_result EQUAL 0 OR l_at EQUAL -1)
		set(l_failures ${l_failures} "${p_name}: refused with \"${p_words}\" expected, exit code ${l_result}" PARENT_SCOPE)
	endif()
endfunction()
if (CMAKE_HOST_SYSTEM_NAME MATCHES "^(Darwin|Linux)$")
	cam_refused(sanitizer "CAM_MIMALLOC does not go with a sanitizer" -DCAM_SANITIZER=asan)
	cam_refused(sanitizer-flags "CAM_MIMALLOC does not go with a sanitizer" -DCMAKE_CXX_FLAGS=-fsanitize=address)
else()
	cam_refused(system "CAM_MIMALLOC works under macOS and Linux only")
endif()

if (l_failures)
	list(JOIN l_failures "\n" l_report)
	message(FATAL_ERROR "mimalloc: wrong\n${l_report}")
endif()
message(STATUS "mimalloc: an option, ${l_count} files checked without it")
