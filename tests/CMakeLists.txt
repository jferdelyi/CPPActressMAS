# Tests of CPPActressMAS: one folder per type of test, one CTest label per type.
#
#   unit/              unit              the pieces of the library alone (doctest)
#   integration/       integration       several environments of one process, through the loopback transport
#   characterization/  characterization  known defects, and the probes of the fixed ones kept as regression tests
#   iso/               iso               the behaviour of ActressMAS v3.1 (C#), compared with the output of its examples
#   examples/          examples          the programs of Examples/, when they are built
#   rust/              rust              the Rust tools of tools/ against a C++ environment (cargo, not under Windows)
#   bench/             perf              the benchmarks, run once (BUILD_BENCH, bench preset)
#
# One type runs with ctest -L <label>. tools/ produces the C# references (oracles, vectors); support/ holds what the
# types share. The tests of the transports and the adapters (label network, and their unit and integration tests) are
# in transports/tests/, with the same labels.

# What every folder of tests shares (CAM_TEST_LIBRARY, cam_doctest_main, cam_add_doctest, the TSan suppressions,
# CAM_RUN_CHECKED, the machine bus of each test) is in support/CamTests.cmake, included by the root CMakeLists.txt.

# Every program of the tests is built with the warnings of the project (CAM_WARNING_OPTIONS, root CMakeLists.txt)
add_compile_options(${CAM_WARNING_OPTIONS})

# The relay of the tests with the rules of the ContainerServer of ActressMAS (support/ActressMasRelay.hpp), as a
# program: the iso tests of RemoteMessages run their port over it. It needs the core only.
if (CAM_TRANSPORT_ACTRESSMAS)
	add_executable(cam_actressmas_relay ${CMAKE_CURRENT_LIST_DIR}/support/actressmas_relay.cpp)
	target_link_libraries(cam_actressmas_relay CPPActressMAS::test_support ${CAM_TEST_LIBRARY})
endif()

# ---------------------------------------------------------------- one folder per type
add_subdirectory(unit)
add_subdirectory(integration)
add_subdirectory(characterization)
add_subdirectory(iso)
add_subdirectory(examples)
add_subdirectory(rust)
