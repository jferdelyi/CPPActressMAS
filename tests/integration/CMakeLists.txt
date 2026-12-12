# Integration tests: several environments of one process, connected through the loopback transport (label integration).
set(CAM_TEST_TYPE integration)

# Environments connected through the loopback transport, in memory and serializing.
cam_add_doctest(loopback cam_loopback_tests loopback.cpp)

# Three-step agent migration between environments connected through the loopback transport.
cam_add_doctest(migration cam_migration_tests migration.cpp)

# Environments of one process without configuration, reaching each other through the loopback of the process.
cam_add_doctest(transparent_loopback cam_transparent_loopback_tests transparent_loopback.cpp)

# The loopback across the processes of one machine: the program starts itself again as a peer (its own main), so the
# test needs no service; the two processes meet in the rendezvous folder of the test.
add_executable(cam_machine_tests machine.cpp)
target_link_libraries(cam_machine_tests cam_test_support ${CAM_TEST_LIBRARY})
# The end of an environment or a client runs alone: a busy machine delays the woken reader of the bus more than the
# sleep it replaces
set(CAM_MACHINE_CLOSE_CASE "the end of an environment or a client of the machine does not wait for the reader of the machine bus")
add_test(NAME integration.machine COMMAND cam_machine_tests "--test-case-exclude=${CAM_MACHINE_CLOSE_CASE}")
set_tests_properties(integration.machine PROPERTIES LABELS integration TIMEOUT 180)
cam_apply_tsan_suppressions(integration.machine)
add_test(NAME integration.machine.close COMMAND cam_machine_tests "--test-case=${CAM_MACHINE_CLOSE_CASE}")
set_tests_properties(integration.machine.close PROPERTIES LABELS integration RUN_SERIAL ON TIMEOUT 180)
cam_apply_tsan_suppressions(integration.machine.close)

# The REST adapter on 127.0.0.1, a client of cpp-httplib playing the bus (label rest).
if (CAM_ADAPTER_REST)
	cam_add_doctest(rest_adapter cam_rest_adapter_tests rest_adapter.cpp)
	target_include_directories(cam_rest_adapter_tests SYSTEM PRIVATE ${CAM_HTTPLIB_INCLUDES})
	target_link_libraries(cam_rest_adapter_tests CPPActressMAS_rest_adapter)
	set_tests_properties(integration.rest_adapter PROPERTIES LABELS "integration;rest")
endif()

# Each test of this folder gets its own rendezvous folder of the machine bus (tests/CMakeLists.txt)
if (COMMAND cam_isolate_machine_bus)
	cam_isolate_machine_bus()
endif()
