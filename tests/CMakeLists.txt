# Tests of CPPActressMAS: one folder per type of test, one CTest label per type.
#
#   unit/              unit              the pieces of the library alone (doctest)
#   integration/       integration       several environments of one process, through the loopback transport
#   characterization/  characterization  known defects, and the probes of the fixed ones kept as regression tests
#   rust/              rust              the Rust tools of tools/ against a C++ environment (cargo, not under Windows)
#   bench/             perf              the benchmarks, run once (BUILD_BENCH, bench preset)
#
# One type runs with ctest -L <label>. tools/ measures the coverage of the library (coverage.sh); support/ holds what
# the types share. The tests of the transports and the adapters (label network, and their unit and integration tests) are
# in transports/tests/, those of the examples and of the behaviour of the C# (labels examples, iso) in Examples/tests/,
# with the same labels.

# What every folder of tests shares (cam_doctest_main, cam_add_doctest, the TSan suppressions,
# CAM_RUN_CHECKED, the machine bus of each test) is in support/CamTests.cmake, included by the root CMakeLists.txt.

# Every program of the tests is built with the warnings of the project (CAM_WARNING_OPTIONS, root CMakeLists.txt)
add_compile_options(${CAM_WARNING_OPTIONS})

# The relay of the tests with the rules of the ContainerServer of ActressMAS (support/ActressMasRelay.hpp), as a
# program: the iso tests of RemoteMessages run their port over it. It needs the core only.
if (CAM_TRANSPORT_ACTRESSMAS)
	add_executable(cam_actressmas_relay ${CMAKE_CURRENT_LIST_DIR}/support/actressmas_relay.cpp)
	target_link_libraries(cam_actressmas_relay CPPActressMAS::test_support CPPActressMAS::CPPActressMAS)
endif()

# The folders of the future repositories (transports/, Examples/) see the core only through its targets: no CMake file
# of theirs names CMAKE_SOURCE_DIR, no path of theirs climbs out of their folder (support/check_boundaries.cmake)
add_test(NAME structure.boundaries
	COMMAND ${CMAKE_COMMAND} -DCAM_ROOT=${CMAKE_CURRENT_LIST_DIR}/.. -P ${CMAKE_CURRENT_LIST_DIR}/support/check_boundaries.cmake)
set_tests_properties(structure.boundaries PROPERTIES LABELS structure TIMEOUT 60)

# The files that git tracks have LF line endings, only a script is executable, and the shell scripts of the tests are
# (support/check_text_files.cmake); outside a git checkout, the check is skipped
add_test(NAME structure.text_files
	COMMAND ${CMAKE_COMMAND} -DCAM_ROOT=${CMAKE_CURRENT_LIST_DIR}/.. -P ${CMAKE_CURRENT_LIST_DIR}/support/check_text_files.cmake)
set_tests_properties(structure.text_files PROPERTIES LABELS structure TIMEOUT 60
	SKIP_REGULAR_EXPRESSION "text files: skipped")

# The scripts that run the tests (run.sh, run.ps1) know every type of test of README.md (support/check_test_types.cmake)
add_test(NAME structure.test_types
	COMMAND ${CMAKE_COMMAND} -DCAM_ROOT=${CMAKE_CURRENT_LIST_DIR}/..
	-P ${CMAKE_CURRENT_LIST_DIR}/support/check_test_types.cmake)
set_tests_properties(structure.test_types PROPERTIES LABELS structure TIMEOUT 60)

# The ratchet (support/check_metrics.py, figures in metrics.txt): no file over its ceiling, no new cycle between the
# modules, none that grows; without Python 3, the check is skipped
find_package(Python3 COMPONENTS Interpreter QUIET)
if (Python3_Interpreter_FOUND)
	add_test(NAME structure.metrics
		COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_LIST_DIR}/support/check_metrics.py
			${CMAKE_CURRENT_LIST_DIR}/..)
	set_tests_properties(structure.metrics PROPERTIES LABELS structure TIMEOUT 60)
	# The ratchet itself, on small folders made for each case (support/check_metrics_test.py)
	add_test(NAME structure.metrics_check
		COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_LIST_DIR}/support/check_metrics_test.py)
	set_tests_properties(structure.metrics_check PROPERTIES LABELS structure TIMEOUT 60)
	# The reference (support/check_docs.py): Doxygen without a warning, a comment on every entry, a usage for every
	# function a program calls; exit code 77, skipped, without the Doxygen it asks for
	add_test(NAME structure.docs
		COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_LIST_DIR}/support/check_docs.py ${CMAKE_CURRENT_LIST_DIR}/..)
	set_tests_properties(structure.docs PROPERTIES LABELS structure TIMEOUT 300 SKIP_RETURN_CODE 77)
	# The check itself, on small XML files with one fault each (support/check_docs_test.py)
	add_test(NAME structure.docs_check
		COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_LIST_DIR}/support/check_docs_test.py)
	set_tests_properties(structure.docs_check PROPERTIES LABELS structure TIMEOUT 60)
	# The blocks of C++ that the pages show (support/check_snippets.py) compile. Not under Windows: it reads the options
	# and the errors of gcc and clang.
	if (NOT MSVC)
		add_test(NAME structure.snippets
			COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_LIST_DIR}/support/check_snippets.py ${CMAKE_CURRENT_LIST_DIR}/..
				${CMAKE_CXX_COMPILER} ${CMAKE_CURRENT_LIST_DIR}/../include ${CMAKE_CURRENT_LIST_DIR}/../transports
				${CMAKE_CURRENT_LIST_DIR}/../ThirdParty/json/single_include
				${CMAKE_CURRENT_LIST_DIR}/../ThirdParty/ordered-map/include)
		set_tests_properties(structure.snippets PROPERTIES LABELS structure TIMEOUT 120)
		# The check itself, on small pages (support/check_snippets_test.py)
		add_test(NAME structure.snippets_check
			COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_LIST_DIR}/support/check_snippets_test.py)
		set_tests_properties(structure.snippets_check PROPERTIES LABELS structure TIMEOUT 60)
	endif ()
	# The pages of the repository (support/check_readmes.py): no broken link, no name of a file or a test that does not
	# exist, no line too long to be read, a README in each main folder
	add_test(NAME structure.readme
		COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_LIST_DIR}/support/check_readmes.py
			${CMAKE_CURRENT_LIST_DIR}/..)
	set_tests_properties(structure.readme PROPERTIES LABELS structure TIMEOUT 60)
	# The check itself, on small folders with one fault each (support/check_readmes_test.py)
	add_test(NAME structure.readme_check
		COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_LIST_DIR}/support/check_readmes_test.py)
	set_tests_properties(structure.readme_check PROPERTIES LABELS structure TIMEOUT 60)
else()
	add_test(NAME structure.metrics COMMAND ${CMAKE_COMMAND} -E echo "metrics: skipped, no Python 3")
	set_tests_properties(structure.metrics PROPERTIES LABELS structure SKIP_REGULAR_EXPRESSION "metrics: skipped")
	add_test(NAME structure.metrics_check COMMAND ${CMAKE_COMMAND} -E echo "metrics: skipped, no Python 3")
	set_tests_properties(structure.metrics_check PROPERTIES LABELS structure SKIP_REGULAR_EXPRESSION "metrics: skipped")
	foreach (l_name docs docs_check)
		add_test(NAME structure.${l_name} COMMAND ${CMAKE_COMMAND} -E echo "docs: skipped, no Python 3")
		set_tests_properties(structure.${l_name} PROPERTIES LABELS structure SKIP_REGULAR_EXPRESSION "docs: skipped")
	endforeach()
	foreach (l_name readme readme_check)
		add_test(NAME structure.${l_name} COMMAND ${CMAKE_COMMAND} -E echo "readmes: skipped, no Python 3")
		set_tests_properties(structure.${l_name} PROPERTIES LABELS structure SKIP_REGULAR_EXPRESSION "readmes: skipped")
	endforeach()
endif()

# The check of clang-tidy itself, with a false clang-tidy (tools/clang_tidy_test.py): a finding, a header not found or a
# clang-tidy that stops fails it; a bash script, skipped on Windows
if (Python3_Interpreter_FOUND AND NOT WIN32)
	add_test(NAME structure.clang_tidy_check
		COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_LIST_DIR}/tools/clang_tidy_test.py)
	set_tests_properties(structure.clang_tidy_check PROPERTIES LABELS structure TIMEOUT 60)
else()
	add_test(NAME structure.clang_tidy_check
		COMMAND ${CMAKE_COMMAND} -E echo "clang-tidy: skipped, Windows or no Python 3")
	set_tests_properties(structure.clang_tidy_check PROPERTIES LABELS structure SKIP_REGULAR_EXPRESSION
		"clang-tidy: skipped")
endif()

# The runner of the mutations itself, on small repositories made for each case (tools/mutate_test.py): it needs
# Python 3.11 (tomllib) and stops a process group, as only macOS and Linux do; skipped otherwise
if (Python3_Interpreter_FOUND AND Python3_VERSION VERSION_GREATER_EQUAL 3.11 AND NOT WIN32)
	add_test(NAME structure.mutations_check
		COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_LIST_DIR}/tools/mutate_test.py)
	set_tests_properties(structure.mutations_check PROPERTIES LABELS structure TIMEOUT 300)
else()
	add_test(NAME structure.mutations_check
		COMMAND ${CMAKE_COMMAND} -E echo "mutations: skipped, Windows or no Python 3.11")
	set_tests_properties(structure.mutations_check PROPERTIES LABELS structure SKIP_REGULAR_EXPRESSION
		"mutations: skipped")
endif()

# The check of the commits itself, on small repositories made for each case (tools/practices/practices_test.py): it needs
# Python 3.11 (tomllib) and a git hook, as only macOS and Linux run it; skipped otherwise. The quick gate runs the check
if (Python3_Interpreter_FOUND AND Python3_VERSION VERSION_GREATER_EQUAL 3.11 AND NOT WIN32)
	add_test(NAME structure.practices_check
		COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_LIST_DIR}/tools/practices/practices_test.py)
	set_tests_properties(structure.practices_check PROPERTIES LABELS structure TIMEOUT 120)
else()
	add_test(NAME structure.practices_check
		COMMAND ${CMAKE_COMMAND} -E echo "practices: skipped, Windows or no Python 3.11")
	set_tests_properties(structure.practices_check PROPERTIES LABELS structure SKIP_REGULAR_EXPRESSION
		"practices: skipped")
endif()

# Each mutation of mutations.toml still applies to the code: its file is there and its line is there once
# (tools/mutate.py --applies, which copies and builds nothing); without Python 3.11, the check is skipped
if (Python3_Interpreter_FOUND AND Python3_VERSION VERSION_GREATER_EQUAL 3.11)
	add_test(NAME structure.mutations
		COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_LIST_DIR}/tools/mutate.py --applies
			${CMAKE_CURRENT_LIST_DIR}/.. ${CMAKE_CURRENT_LIST_DIR}/mutations.toml)
	set_tests_properties(structure.mutations PROPERTIES LABELS structure TIMEOUT 60)
else()
	add_test(NAME structure.mutations COMMAND ${CMAKE_COMMAND} -E echo "mutations: skipped, no Python 3.11")
	set_tests_properties(structure.mutations PROPERTIES LABELS structure SKIP_REGULAR_EXPRESSION "mutations: skipped")
endif()

# No two files of the tests name the same port of the band where the tests that open sockets take theirs, one range
# per program (support/check_ports.cmake): ctest runs the programs at once
add_test(NAME structure.ports
	COMMAND ${CMAKE_COMMAND} -DCAM_ROOT=${CMAKE_CURRENT_LIST_DIR}/..
	-P ${CMAKE_CURRENT_LIST_DIR}/support/check_ports.cmake)
set_tests_properties(structure.ports PROPERTIES LABELS structure TIMEOUT 60)

# The default image of tests/run.sh --linux has the window packages that the examples need when they open windows by
# default (support/check_linux_image.cmake)
add_test(NAME structure.linux_image
	COMMAND ${CMAKE_COMMAND} -DCAM_ROOT=${CMAKE_CURRENT_LIST_DIR}/..
	-P ${CMAKE_CURRENT_LIST_DIR}/support/check_linux_image.cmake)
set_tests_properties(structure.linux_image PROPERTIES LABELS structure TIMEOUT 60)

# Every action of the CI is pinned by a commit and every image it starts by a digest (support/check_ci_pins.cmake)
add_test(NAME structure.ci_pins
	COMMAND ${CMAKE_COMMAND} -DCAM_ROOT=${CMAKE_CURRENT_LIST_DIR}/..
	-P ${CMAKE_CURRENT_LIST_DIR}/support/check_ci_pins.cmake)
set_tests_properties(structure.ci_pins PROPERTIES LABELS structure TIMEOUT 60)

# The Release options of the core as CMake writes them (support/check_release_flags.cmake): no -march=native unless
# CAM_NATIVE_ARCH asks for it, link-time optimization where the toolchain supports it, in a multi-configuration
# generator too; the core is configured in a scratch folder, nothing is built
add_test(NAME structure.release_flags
	COMMAND ${CMAKE_COMMAND} -DCAM_ROOT=${CMAKE_CURRENT_LIST_DIR}/.. -DCAM_WORK=${CMAKE_CURRENT_BINARY_DIR}/structure/release-flags
		-DCAM_CC=${CMAKE_C_COMPILER} -DCAM_CXX=${CMAKE_CXX_COMPILER} "-DCAM_GENERATOR=${CMAKE_GENERATOR}"
		-P ${CMAKE_CURRENT_LIST_DIR}/support/check_release_flags.cmake)
set_tests_properties(structure.release_flags PROPERTIES LABELS structure TIMEOUT 300
	SKIP_REGULAR_EXPRESSION "release flags: skipped")

# mimalloc stays an option (support/check_mimalloc.cmake): nothing of it in a build that does not ask for it, and a clear
# refusal with a sanitizer or on a system where it does not work; nothing is built nor downloaded
add_test(NAME structure.mimalloc
	COMMAND ${CMAKE_COMMAND} -DCAM_ROOT=${CMAKE_CURRENT_LIST_DIR}/.. -DCAM_WORK=${CMAKE_CURRENT_BINARY_DIR}/structure/allocator
		-DCAM_CC=${CMAKE_C_COMPILER} -DCAM_CXX=${CMAKE_CXX_COMPILER} "-DCAM_GENERATOR=${CMAKE_GENERATOR}"
		-P ${CMAKE_CURRENT_LIST_DIR}/support/check_mimalloc.cmake)
set_tests_properties(structure.mimalloc PROPERTIES LABELS structure TIMEOUT 300)

# The core is split into its public headers (include/CPPActressMAS) and its sources (src/CPPActressMAS), and each header
# compiles alone, as a project outside CPPActressMAS includes it, a public one without the internal headers, without
# the transitive includes of the standard library under libc++ (support/check_headers.cmake); nothing is linked
add_test(NAME structure.headers
	COMMAND ${CMAKE_COMMAND} -DCAM_ROOT=${CMAKE_CURRENT_LIST_DIR}/.. -DCAM_WORK=${CMAKE_CURRENT_BINARY_DIR}/structure/headers
		-DCAM_CC=${CMAKE_C_COMPILER} -DCAM_CXX=${CMAKE_CXX_COMPILER} "-DCAM_GENERATOR=${CMAKE_GENERATOR}"
		-P ${CMAKE_CURRENT_LIST_DIR}/support/check_headers.cmake)
set_tests_properties(structure.headers PROPERTIES LABELS structure TIMEOUT 600)

# The core serves a project outside CPPActressMAS (support/check_install.cmake): built static and shared in a scratch
# folder, installed (the headers of include/CPPActressMAS, no other) and found by find_package, then added as a
# subproject; a program built against it (with the compilers, the configuration and the flags of this build) and run
# each time; an include of the core other than <CPPActressMAS/...>, or of an internal header, must not compile
add_test(NAME structure.install
	COMMAND ${CMAKE_COMMAND} -DCAM_ROOT=${CMAKE_CURRENT_LIST_DIR}/.. -DCAM_WORK=${CMAKE_CURRENT_BINARY_DIR}/structure/install
		-DCAM_CC=${CMAKE_C_COMPILER} -DCAM_CXX=${CMAKE_CXX_COMPILER} "-DCAM_GENERATOR=${CMAKE_GENERATOR}"
		-DCAM_CONFIG=$<CONFIG> "-DCAM_CXX_FLAGS=${CMAKE_CXX_FLAGS}"
		"-DCAM_EXE_LINKER_FLAGS=${CMAKE_EXE_LINKER_FLAGS}" "-DCAM_SHARED_LINKER_FLAGS=${CMAKE_SHARED_LINKER_FLAGS}"
		-P ${CMAKE_CURRENT_LIST_DIR}/support/check_install.cmake)
set_tests_properties(structure.install PROPERTIES LABELS structure TIMEOUT 900)

# The MQTT transport builds against each OpenSSL that CAM_TEST_OPENSSL_ROOTS names in the environment, for example
# OpenSSL 3 and 4 (support/check_openssl.cmake): configured in a scratch folder from the sources of libmosquitto and
# cJSON this build fetched, the example AdapterMqtt built each time with the warnings as errors; without the variable,
# the check is skipped
if (CAM_TRANSPORT_MQTT)
	include(FetchContent)
	FetchContent_GetProperties(libmosquitto)
	FetchContent_GetProperties(cJSON)
	add_test(NAME structure.openssl
		COMMAND ${CMAKE_COMMAND} -DCAM_ROOT=${CMAKE_CURRENT_LIST_DIR}/.. -DCAM_WORK=${CMAKE_CURRENT_BINARY_DIR}/structure/openssl
			-DCAM_CC=${CMAKE_C_COMPILER} -DCAM_CXX=${CMAKE_CXX_COMPILER} "-DCAM_GENERATOR=${CMAKE_GENERATOR}"
			-DCAM_MOSQUITTO_SOURCE=${libmosquitto_SOURCE_DIR} -DCAM_CJSON_SOURCE=${cjson_SOURCE_DIR}
			-P ${CMAKE_CURRENT_LIST_DIR}/support/check_openssl.cmake)
	set_tests_properties(structure.openssl PROPERTIES LABELS structure TIMEOUT 1800
		SKIP_REGULAR_EXPRESSION "openssl: skipped")
endif()

# ---------------------------------------------------------------- one folder per type
add_subdirectory(unit)
add_subdirectory(integration)
add_subdirectory(characterization)
add_subdirectory(rust)
