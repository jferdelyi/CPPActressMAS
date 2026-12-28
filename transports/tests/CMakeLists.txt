# Tests of the transports and the adapters: one folder per type, with the labels of the tests of the core.
#
#   unit/         unit         the ActressMAS transport without a connection; enable_all()
#   integration/  integration  the REST adapter on 127.0.0.1 (plus rest)
#   network/      network      the network transports and the MQTT adapter (plus mqtt, zenoh or actressmas)

# Every program of the tests is built with the warnings of the project (CAM_WARNING_OPTIONS, root CMakeLists.txt)
add_compile_options(${CAM_WARNING_OPTIONS})

# The certificates of the encrypted links, made once per run of ctest before the tests that need them (their fixture is
# "certificates"); without bash or openssl, those tests are skipped.
find_program(CAM_BASH bash)
find_program(CAM_OPENSSL openssl)
set(CAM_TEST_CERTIFICATES "")
if (CAM_BASH AND CAM_OPENSSL AND NOT WIN32)
	set(CAM_TEST_CERTIFICATES "${CMAKE_CURRENT_BINARY_DIR}/certificates")
	add_test(NAME network.certificates
		COMMAND ${CAM_BASH} ${PROJECT_SOURCE_DIR}/tests/tools/certificates.sh ${CAM_TEST_CERTIFICATES})
	set_tests_properties(network.certificates PROPERTIES LABELS "network;integration" TIMEOUT 60
		FIXTURES_SETUP certificates)
endif()

add_subdirectory(unit)
add_subdirectory(integration)
add_subdirectory(network)
