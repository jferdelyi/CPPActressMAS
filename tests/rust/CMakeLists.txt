# The Rust tools (tools/: the cam-protocol library, the cam command line and the console; and the window of the
# wanderers of the examples) against a C++ environment: cargo runs their tests, including those that need the hosts
# built here (CAM_ADMIN_HOST, CAM_WANDERERS_HOST), under Windows too. The hosts are built even without cargo (their
# warnings count), the test is added only when cargo is found.
set(CAM_TEST_TYPE rust)

add_executable(cam_admin_host admin_host.cpp)
target_link_libraries(cam_admin_host CPPActressMAS_transports)
# The host of the wanderers: the example Wanderers, built here too, so that the tests of the wanderers need no
# BUILD_EXAMPLES
add_executable(cam_wanderers_host ${CMAKE_SOURCE_DIR}/Examples/17-wanderers/Wanderers.cpp)
target_link_libraries(cam_wanderers_host CPPActressMAS_transports)

find_program(CAM_CARGO cargo)
if (NOT CAM_CARGO)
	message(STATUS "cargo not found: the tests of the Rust tools (rust.cam) are not added")
	return()
endif()
# The version tools/Cargo.toml asks (rust-version): an older cargo would refuse the workspace
execute_process(COMMAND ${CAM_CARGO} --version OUTPUT_VARIABLE l_cargo_version RESULT_VARIABLE l_cargo_result ERROR_QUIET)
string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+" l_cargo_version "${l_cargo_version}")
if (NOT l_cargo_result EQUAL 0 OR l_cargo_version VERSION_LESS 1.100)
	message(STATUS "cargo ${l_cargo_version} is older than 1.100 (tools/Cargo.toml): the tests of the Rust tools (rust.cam) are not added")
	return()
endif()

# One cargo build folder per build of the project: two presets tested at once never share it. The tests on Zenoh and
# MQTT (named over_zenoh, over_mqtt) run apart, only when the host is built with that transport, as the network tests of
# the C++; without a broker (CAM_MQTT_HOST, CAM_MQTT_PORT), the MQTT ones say SKIP and ctest counts them skipped
add_test(NAME rust.cam COMMAND ${CAM_CARGO} test --locked --manifest-path ${CMAKE_SOURCE_DIR}/tools/Cargo.toml --workspace -- --include-ignored --skip over_zenoh --skip over_mqtt)
set_tests_properties(rust.cam PROPERTIES LABELS rust TIMEOUT 600
	ENVIRONMENT "CAM_ADMIN_HOST=$<TARGET_FILE:cam_admin_host>;CAM_WANDERERS_HOST=$<TARGET_FILE:cam_wanderers_host>;CARGO_TARGET_DIR=${CMAKE_BINARY_DIR}/cargo-target")
cam_apply_tsan_suppressions(rust.cam)
# Its deadline counts the build of the whole workspace (Zenoh included) before the tests: on the macOS runner of the
# CI, 467 s, then more than 600 s while ctest ran eight tests at once
if (APPLE)
	set_tests_properties(rust.cam PROPERTIES TIMEOUT 1200)
endif()
if (CAM_TRANSPORT_ZENOH)
	add_test(NAME rust.cam.zenoh COMMAND ${CAM_CARGO} test --locked --manifest-path ${CMAKE_SOURCE_DIR}/tools/Cargo.toml --workspace -- --include-ignored over_zenoh)
	set_tests_properties(rust.cam.zenoh PROPERTIES LABELS "rust;zenoh" TIMEOUT 600 RUN_SERIAL TRUE DEPENDS rust.cam
		ENVIRONMENT "CAM_ADMIN_HOST=$<TARGET_FILE:cam_admin_host>;CAM_WANDERERS_HOST=$<TARGET_FILE:cam_wanderers_host>;CARGO_TARGET_DIR=${CMAKE_BINARY_DIR}/cargo-target")
	cam_apply_tsan_suppressions(rust.cam.zenoh)
endif()
if (CAM_TRANSPORT_MQTT)
	add_test(NAME rust.cam.mqtt COMMAND ${CAM_CARGO} test --locked --manifest-path ${CMAKE_SOURCE_DIR}/tools/Cargo.toml --workspace -- --include-ignored --nocapture over_mqtt)
	set_tests_properties(rust.cam.mqtt PROPERTIES LABELS "rust;mqtt" TIMEOUT 600 RUN_SERIAL TRUE DEPENDS rust.cam SKIP_REGULAR_EXPRESSION "SKIP: CAM_MQTT_HOST"
		RESOURCE_LOCK mqtt-broker
		ENVIRONMENT "CAM_ADMIN_HOST=$<TARGET_FILE:cam_admin_host>;CAM_WANDERERS_HOST=$<TARGET_FILE:cam_wanderers_host>;CARGO_TARGET_DIR=${CMAKE_BINARY_DIR}/cargo-target")
	cam_apply_tsan_suppressions(rust.cam.mqtt)
endif()
cam_isolate_machine_bus()
