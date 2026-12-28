# Network tests (label network, plus the transport: mqtt or zenoh). Each program registers the transports of this build
# (CPPActressMAS_transports) and skips (exit code 77) when its transport is not built or, for MQTT, when no broker is given; ctest -LE network keeps a run off the network.

# MQTT: needs a broker, CAM_MQTT_HOST and CAM_MQTT_PORT in the environment. Its reconnection case stops the broker
# (CAM_MQTT_BROKER_CONTROL): every test of the broker takes the lock mqtt-broker, so that none runs meanwhile.
add_executable(cam_network_tests network_tests.cpp)
target_link_libraries(cam_network_tests CPPActressMAS::test_support CPPActressMAS_transports)
add_test(NAME network.mqtt COMMAND cam_network_tests)
set_tests_properties(network.mqtt PROPERTIES LABELS "network;mqtt" SKIP_RETURN_CODE 77 TIMEOUT 120
	RESOURCE_LOCK mqtt-broker)
cam_apply_tsan_suppressions(network.mqtt)

# MQTT, with the broker of the test itself, which answers no more, cuts or refuses: needs no other broker, so it runs
# wherever the transport is built, but on Windows (sockets of POSIX).
if (CAM_TRANSPORT_MQTT AND NOT WIN32)
	add_executable(cam_mqtt_silent_tests mqtt_silent_tests.cpp)
	target_link_libraries(cam_mqtt_silent_tests cam_doctest_main CPPActressMAS::test_support CPPActressMAS_mqtt
		$<TARGET_NAME_IF_EXISTS:CPPActressMAS_mqtt_adapter>)
	add_test(NAME network.mqtt_silent COMMAND cam_mqtt_silent_tests)
	set_tests_properties(network.mqtt_silent PROPERTIES LABELS "network;mqtt" TIMEOUT 120)
	cam_apply_tsan_suppressions(network.mqtt_silent)
endif()

# Zenoh: two peers of the process on 127.0.0.1, explicit endpoints, no multicast; opens sockets.
add_executable(cam_zenoh_tests zenoh_tests.cpp)
target_link_libraries(cam_zenoh_tests CPPActressMAS::test_support CPPActressMAS_transports)
add_test(NAME network.zenoh COMMAND cam_zenoh_tests)
set_tests_properties(network.zenoh PROPERTIES LABELS "network;zenoh" SKIP_RETURN_CODE 77 TIMEOUT 180)
cam_apply_tsan_suppressions(network.zenoh)

# The opening of the Zenoh transport itself, without the facade: what it refuses, and what a failed one leaves.
if (CAM_TRANSPORT_ZENOH)
	add_executable(cam_zenoh_open_tests zenoh_open_tests.cpp zenoh_failed_open_tests.cpp)
	target_link_libraries(cam_zenoh_open_tests cam_doctest_main CPPActressMAS::test_support CPPActressMAS_transports)
	add_test(NAME network.zenoh_open COMMAND cam_zenoh_open_tests)
	set_tests_properties(network.zenoh_open PROPERTIES LABELS "network;zenoh" TIMEOUT 120)
	cam_apply_tsan_suppressions(network.zenoh_open)
endif()

# Zenoh with certificates, those that the test "certificates" makes (transports/tests/CMakeLists.txt); on Windows, the
# sockets of POSIX are missing.
if (CAM_TRANSPORT_ZENOH AND NOT WIN32)
	add_executable(cam_zenoh_tls_tests zenoh_tls_tests.cpp)
	target_link_libraries(cam_zenoh_tls_tests CPPActressMAS::test_support CPPActressMAS_transports)
	add_test(NAME network.zenoh_tls COMMAND cam_zenoh_tls_tests)
	set_tests_properties(network.zenoh_tls PROPERTIES LABELS "network;zenoh" SKIP_RETURN_CODE 77 TIMEOUT 180
		FIXTURES_REQUIRED certificates ENVIRONMENT "CAM_TEST_CERTIFICATES=${CAM_TEST_CERTIFICATES}")
	cam_apply_tsan_suppressions(network.zenoh_tls)
endif()

# Under ThreadSanitizer, the case that closes sessions while callbacks run, without the suppression race:into_context: it
# covers any report on a closure, the ones about its freeing included, but for a few that made network.zenoh fail now and
# then. The reports on the allocation are expected here (exitcode=0); one on the freeing fails the test. The lock keeps
# the two programs off the same ports.
if (CAM_SANITIZER STREQUAL "tsan")
	file(READ ${CAM_TSAN_SUPPRESSIONS} l_suppressions)
	string(REPLACE "\nrace:into_context\n" "\n" l_suppressions "${l_suppressions}")
	file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/tsan_closures.txt "${l_suppressions}")
	add_test(NAME network.zenoh.closures COMMAND cam_zenoh_tests "--test-case=*leaves again and again*")
	set_tests_properties(network.zenoh.closures PROPERTIES LABELS "network;zenoh" SKIP_RETURN_CODE 77 TIMEOUT 120
		FAIL_REGULAR_EXPRESSION "SUMMARY: ThreadSanitizer: data race [^\n]* in operator delete"
		ENVIRONMENT "TSAN_OPTIONS=suppressions=${CMAKE_CURRENT_BINARY_DIR}/tsan_closures.txt:exitcode=0")
	set_property(TEST network.zenoh network.zenoh.closures PROPERTY RESOURCE_LOCK zenoh-ports)
endif()

# ActressMAS: containers of this process on 127.0.0.1, through the relay of the tests (support/ActressMasRelay.hpp),
# which follows the rules of the ContainerServer of the C#; opens sockets, needs no service. Built with the transport
# only.
if (CAM_TRANSPORT_ACTRESSMAS)
	add_executable(cam_actressmas_tests actressmas_tests.cpp)
	target_link_libraries(cam_actressmas_tests CPPActressMAS::test_support CPPActressMAS_transports)
	add_test(NAME network.actressmas COMMAND cam_actressmas_tests)
	set_tests_properties(network.actressmas PROPERTIES LABELS "network;actressmas" TIMEOUT 180)
	cam_apply_tsan_suppressions(network.actressmas)
endif()

# The MQTT adapter: the external bus is played by a client of libmosquitto (its headers and library, as the transport
# takes them); needs a broker, as network.mqtt. Built with the adapter only.
if (CAM_ADAPTER_MQTT)
	add_executable(cam_mqtt_adapter_tests mqtt_adapter_tests.cpp)
	target_link_libraries(cam_mqtt_adapter_tests CPPActressMAS::test_support CPPActressMAS_mqtt_adapter)
	add_test(NAME network.mqtt_adapter COMMAND cam_mqtt_adapter_tests)
	set_tests_properties(network.mqtt_adapter PROPERTIES LABELS "network;mqtt" SKIP_RETURN_CODE 77 TIMEOUT 120
		RESOURCE_LOCK mqtt-broker)
	cam_apply_tsan_suppressions(network.mqtt_adapter)
endif()

# Each test of this folder gets its own rendezvous folder of the machine bus (CamTests.cmake)
if (COMMAND cam_isolate_machine_bus)
	cam_isolate_machine_bus()
endif()
