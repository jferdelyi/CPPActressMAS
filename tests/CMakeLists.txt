# Tests of CPPActressMAS: one folder per type of test, one CTest label per type.
#
#   unit/              unit              the pieces of the library alone (doctest)
#   integration/       integration       several environments of one process, through the loopback transport
#   network/           network           the network transports (plus mqtt or zenoh), skipped without them
#   characterization/  characterization  known defects, and the probes of the fixed ones kept as regression tests
#   iso/               iso               the behaviour of ActressMAS v3.1 (C#), compared with the output of its examples
#   examples/          examples          the programs of Examples/, when they are built
#   rust/              rust              the Rust tools of tools/ against a C++ environment (cargo, not under Windows)
#   bench/             perf              the benchmarks, run once (BUILD_BENCH, bench preset)
#
# One type runs with ctest -L <label>. tools/ produces the C# references (oracles, vectors); support/ holds what the
# types share.

set(CAM_SANITIZER "" CACHE STRING "Sanitizer this build is instrumented with: asan, tsan or empty (selects the crash probes)")

set(CAM_TEST_LIBRARY CPPActressMAS)
if (NOT TARGET CPPActressMAS)
	set(CAM_TEST_LIBRARY CPPActressMASStatic)
endif()
set(CAM_DOCTEST_HEADER ${CMAKE_SOURCE_DIR}/ThirdParty/doctest/doctest/doctest.h)
if (NOT EXISTS ${CAM_DOCTEST_HEADER})
	message(FATAL_ERROR "ThirdParty/doctest is missing: run git submodule update --init --depth 1")
endif()

# Every program of the tests is built with the warnings of the project (CAM_WARNING_OPTIONS, root CMakeLists.txt)
add_compile_options(${CAM_WARNING_OPTIONS})

# ---------------------------------------------------------------- shared by the types
add_library(cam_test_support INTERFACE)
target_include_directories(cam_test_support INTERFACE ${CMAKE_CURRENT_LIST_DIR}/support)
# doctest is a dependency: its warnings are not those of the project
target_include_directories(cam_test_support SYSTEM INTERFACE ${CMAKE_SOURCE_DIR}/ThirdParty/doctest)

add_library(cam_doctest_main STATIC support/doctest_main.cpp)
target_link_libraries(cam_doctest_main PUBLIC cam_test_support)

# The races known inside the dependencies (support/tsan_suppressions.txt) are suppressed for the ordinary tests; the
# crash probes of characterization/ must see every race.
set(CAM_TSAN_SUPPRESSIONS ${CMAKE_CURRENT_LIST_DIR}/support/tsan_suppressions.txt)
function(cam_apply_tsan_suppressions p_test)
	if (CAM_SANITIZER STREQUAL "tsan")
		set_property(TEST ${p_test} APPEND PROPERTY ENVIRONMENT "TSAN_OPTIONS=suppressions=${CAM_TSAN_SUPPRESSIONS}")
	endif()
endfunction()

# A test that passes on a regular expression ignores its exit code (CTest): a program that prints the expected line then
# exits with an error, or a report of a sanitizer printed after that line, must still fail it. Such a test runs its
# command behind CAM_RUN_CHECKED, which prints "cam: exit code <code>" for an error exit code, and
# cam_fail_on_sanitizer_report fails it on that line or on a report. Called after the properties of the tests are set,
# never for the tests that expect a failure (crash probes, failing verdicts of the tools).
set(CAM_RUN_CHECKED "${CMAKE_COMMAND};-P;${CMAKE_CURRENT_LIST_DIR}/support/run_checked.cmake;--" CACHE INTERNAL
	"Runs a command and reports an error exit code (tests/bench/ is added from the root folder)")
function(cam_fail_on_sanitizer_report)
	foreach (l_test IN LISTS ARGN)
		get_test_property(${l_test} FAIL_REGULAR_EXPRESSION l_fail)
		if (NOT l_fail)
			set_tests_properties(${l_test} PROPERTIES FAIL_REGULAR_EXPRESSION "Sanitizer;runtime error;cam: exit code")
		else()
			set_tests_properties(${l_test} PROPERTIES FAIL_REGULAR_EXPRESSION "${l_fail};Sanitizer;runtime error;cam: exit code")
		endif()
	endforeach()
endfunction()

# A doctest program of the type of its folder (CAM_TEST_TYPE): target p_target built from the other arguments, test
# <type>.<p_name>, label <type>.
function(cam_add_doctest p_name p_target)
	add_executable(${p_target} ${ARGN})
	target_link_libraries(${p_target} cam_doctest_main ${CAM_TEST_LIBRARY})
	add_test(NAME ${CAM_TEST_TYPE}.${p_name} COMMAND ${p_target})
	set_tests_properties(${CAM_TEST_TYPE}.${p_name} PROPERTIES LABELS ${CAM_TEST_TYPE} TIMEOUT 300)
	cam_apply_tsan_suppressions(${CAM_TEST_TYPE}.${p_name})
endfunction()

# ---------------------------------------------------------------- the machine bus of each test
# Without configuration, the environments of the processes of one machine meet in their namespace (loopback, machine
# scope). The tests run at once (ctest -j) and would meet in "default": each test gets its own rendezvous folder
# (CAM_LOCAL_DIR), short enough for a socket path (104 characters under macOS). Each folder of tests calls it last;
# the base is computed in the function, for a folder added beside this one (tests/bench, from the root) as well.
function(cam_isolate_machine_bus)
	if (WIN32)
		file(TO_CMAKE_PATH "$ENV{TEMP}" l_base)
		set(l_base "${l_base}/cam-tests")
	else()
		set(l_base "/tmp/cam-tests-$ENV{USER}")
	endif()
	get_directory_property(l_tests TESTS)
	foreach (l_test IN LISTS l_tests)
		string(SHA1 l_hash "${CMAKE_BINARY_DIR}/${l_test}")
		string(SUBSTRING "${l_hash}" 0 10 l_hash)
		set_property(TEST ${l_test} APPEND PROPERTY ENVIRONMENT "CAM_LOCAL_DIR=${l_base}/${l_hash}")
	endforeach()
endfunction()

# ---------------------------------------------------------------- one folder per type
add_subdirectory(unit)
add_subdirectory(integration)
add_subdirectory(network)
add_subdirectory(characterization)
add_subdirectory(iso)
add_subdirectory(examples)
add_subdirectory(rust)
