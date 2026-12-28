# Integration tests: several environments of one process, connected through the loopback transport (label integration).
set(CAM_TEST_TYPE integration)

# Environments connected through the loopback transport, in memory and serializing.
cam_add_doctest(loopback cam_loopback_tests loopback.cpp)

# Three-step agent migration between environments connected through the loopback transport.
cam_add_doctest(migration cam_migration_tests migration.cpp)

# What the outside sees of an agent that moves: a request it answers, an agent made public.
cam_add_doctest(migration_requests cam_migration_requests_tests migration_requests.cpp)

# The answers of one environment to each offer and each control of a migration, written by a bare endpoint.
cam_add_doctest(migration_answers cam_migration_answers_tests migration_answers.cpp)

# Environments of one process without configuration, reaching each other through the loopback of the process.
cam_add_doctest(transparent_loopback cam_transparent_loopback_tests transparent_loopback.cpp)

# The loopback across the processes of one machine: the program starts itself again as a peer (its own main), so the
# test needs no service; the two processes meet in the rendezvous folder of the test.
add_executable(cam_machine_tests machine.cpp)
target_link_libraries(cam_machine_tests cam_test_support CPPActressMAS::CPPActressMAS cam_core_internal)
# The end of an environment or a client runs alone: a busy machine delays the woken reader of the bus more than the
# sleep it replaces
set(CAM_MACHINE_CLOSE_CASE "the end of an environment or a client of the machine does not wait for the reader of the machine bus")
add_test(NAME integration.machine COMMAND cam_machine_tests "--test-case-exclude=${CAM_MACHINE_CLOSE_CASE}")
set_tests_properties(integration.machine PROPERTIES LABELS integration TIMEOUT 180)
cam_apply_tsan_suppressions(integration.machine)
add_test(NAME integration.machine.close COMMAND cam_machine_tests "--test-case=${CAM_MACHINE_CLOSE_CASE}")
set_tests_properties(integration.machine.close PROPERTIES LABELS integration RUN_SERIAL ON TIMEOUT 180)
cam_apply_tsan_suppressions(integration.machine.close)

# The tests that reach the loopback transport, an internal header of the core
foreach (l_target IN ITEMS cam_loopback_tests cam_migration_tests cam_migration_answers_tests cam_transparent_loopback_tests)
	target_link_libraries(${l_target} cam_core_internal)
endforeach()

# Each test of this folder gets its own rendezvous folder of the machine bus (tests/CMakeLists.txt)
if (COMMAND cam_isolate_machine_bus)
	cam_isolate_machine_bus()
endif()
