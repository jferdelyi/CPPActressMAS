# What the tests of every folder share (the core in tests/, the transports, the examples): included by the root
# CMakeLists.txt before any folder of tests, when the tests are built. The headers of tests/support/ are the target
# CPPActressMAS::test_support, defined by the root even without the tests.

set(CAM_SANITIZER "" CACHE STRING "Sanitizer this build is instrumented with: asan, tsan or empty (selects the crash probes)")

set(CAM_TEST_LIBRARY CPPActressMAS)
if (NOT TARGET CPPActressMAS)
	set(CAM_TEST_LIBRARY CPPActressMASStatic)
endif()
if (NOT EXISTS ${CMAKE_CURRENT_LIST_DIR}/../../ThirdParty/doctest/doctest/doctest.h)
	message(FATAL_ERROR "ThirdParty/doctest is missing: run git submodule update --init --depth 1")
endif()

add_library(cam_doctest_main STATIC ${CMAKE_CURRENT_LIST_DIR}/doctest_main.cpp)
target_link_libraries(cam_doctest_main PUBLIC CPPActressMAS::test_support)
target_compile_options(cam_doctest_main PRIVATE ${CAM_WARNING_OPTIONS})

# The races known inside the dependencies (tsan_suppressions.txt) are suppressed for the ordinary tests; the crash probes
# of tests/characterization/ must see every race.
set(CAM_TSAN_SUPPRESSIONS ${CMAKE_CURRENT_LIST_DIR}/tsan_suppressions.txt)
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
set(CAM_RUN_CHECKED "${CMAKE_COMMAND};-P;${CMAKE_CURRENT_LIST_DIR}/run_checked.cmake;--" CACHE INTERNAL
	"Runs a command and reports an error exit code")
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

# Without configuration, the environments of the processes of one machine meet in their namespace (loopback, machine
# scope). The tests run at once (ctest -j) and would meet in "default": each test gets its own rendezvous folder
# (CAM_LOCAL_DIR), short enough for a socket path (104 characters under macOS). Each folder of tests calls it last.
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
