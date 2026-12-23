# Checks that no two test programs share a network port:
# cmake -DCAM_ROOT=<source folder> -P check_ports.cmake
#
# The tests that open sockets take their ports from the band 17400 to 17599, one range per program (tests/README.md).
# ctest runs programs at once: two of them on the same port, one listening, the other listening too or expecting nobody
# there, fail at random. Each number of the band may therefore appear in one file of the tests only. A file whose
# transport only records the URLs it is given opens no socket, and is left out.
if (NOT CAM_ROOT)
	message(FATAL_ERROR "usage: cmake -DCAM_ROOT=<source folder> -P check_ports.cmake")
endif()
get_filename_component(CAM_ROOT "${CAM_ROOT}" ABSOLUTE)

# The C++ tests, the benchmarks and the tests of the examples; the Rust tests and examples of the tools and of the
# wanderers
file(GLOB_RECURSE l_files
	"${CAM_ROOT}/tests/*.cpp" "${CAM_ROOT}/tests/*.hpp" "${CAM_ROOT}/tests/*CMakeLists.txt"
	"${CAM_ROOT}/transports/tests/*.cpp" "${CAM_ROOT}/transports/tests/*.hpp"
	"${CAM_ROOT}/transports/tests/*CMakeLists.txt"
	"${CAM_ROOT}/Examples/tests/*.cpp" "${CAM_ROOT}/Examples/tests/*.hpp" "${CAM_ROOT}/Examples/tests/*CMakeLists.txt")
file(GLOB l_rust_files
	"${CAM_ROOT}/tools/*/tests/*.rs" "${CAM_ROOT}/tools/*/examples/*.rs" "${CAM_ROOT}/Examples/*/*/tests/*.rs")
list(APPEND l_files ${l_rust_files})
# Its transport factory records the URLs of the environment and opens nothing
list(REMOVE_ITEM l_files "${CAM_ROOT}/tests/unit/network_config.cpp")
list(SORT l_files)

set(l_ports)
set(l_clashes)
foreach (l_file IN LISTS l_files)
	file(RELATIVE_PATH l_shown "${CAM_ROOT}" "${l_file}")
	file(STRINGS "${l_file}" l_lines REGEX "17[45][0-9][0-9]")
	set(l_numbers)
	foreach (l_line IN LISTS l_lines)
		string(REGEX MATCHALL "[0-9]+" l_found "${l_line}")
		foreach (l_number IN LISTS l_found)
			if (l_number MATCHES "^17[45][0-9][0-9]$")
				list(APPEND l_numbers ${l_number})
			endif()
		endforeach()
	endforeach()
	list(REMOVE_DUPLICATES l_numbers)
	foreach (l_number IN LISTS l_numbers)
		if (DEFINED l_owner_${l_number})
			list(APPEND l_clashes "port ${l_number}: ${l_owner_${l_number}} and ${l_shown}")
		else()
			set(l_owner_${l_number} "${l_shown}")
			list(APPEND l_ports ${l_number})
		endif()
	endforeach()
endforeach()

list(LENGTH l_files l_checked)
list(LENGTH l_ports l_count)
if (l_clashes)
	list(JOIN l_clashes "\n" l_report)
	message(FATAL_ERROR "ports: shared by two files of the tests\n${l_report}")
endif()
message(STATUS "ports: ${l_checked} files checked, ${l_count} ports, each in one file")
