# Tests of the examples (label examples): the programs of Examples/, when they are built (BUILD_EXAMPLES). They check
# that an example runs and shows what it is meant to show; the behaviour of the C# is checked by iso/.
# The tests that pass on a regular expression run behind CAM_RUN_CHECKED: an error exit code fails them too.
set(CAM_TEST_TYPE examples)

# ---------------------------------------------------------------- approval
add_executable(cam_approve approve.cpp)
target_link_libraries(cam_approve CPPActressMAS::test_support)
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/approval)

# Runs an example, normalises its output (UUIDs, durations, optional line sort) and compares it with
# expected/<example>.txt. The expected files pin the current C++ behaviour, not the C# oracle.
function(cam_add_approval p_example p_sort)
	if (TARGET ${p_example})
		set(l_args)
		if (p_sort)
			list(APPEND l_args --sort)
		endif()
		add_test(NAME examples.${p_example}.approval
			COMMAND cam_approve ${l_args}
				${CMAKE_CURRENT_LIST_DIR}/expected/${p_example}.txt
				${CMAKE_CURRENT_BINARY_DIR}/approval/${p_example}.actual.txt
				$<TARGET_FILE:${p_example}>)
		set_tests_properties(examples.${p_example}.approval PROPERTIES LABELS examples TIMEOUT 120)
		cam_apply_tsan_suppressions(examples.${p_example}.approval)
	endif()
endfunction()

# The rewritten examples: the same output at each run, or the same lines once sorted (ON) when agents print in parallel
cam_add_approval(Hello OFF)
cam_add_approval(Messages OFF)
cam_add_approval(Broadcast ON)
cam_add_approval(Objects OFF)
cam_add_approval(Observables OFF)
cam_add_approval(Ask OFF)
cam_add_approval(SaveRestore OFF)
cam_add_approval(Migration OFF)
cam_add_approval(Admin OFF)
cam_add_approval(ContractNet OFF)
cam_add_approval(Rumour OFF)
cam_add_approval(Market OFF)
cam_add_approval(Dispatch OFF)
if (TARGET Skynet)
	add_test(NAME examples.Skynet.sum COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:Skynet>)
	set_tests_properties(examples.Skynet.sum PROPERTIES LABELS examples PASS_REGULAR_EXPRESSION "Sum 49995000" TIMEOUT 300)
	cam_apply_tsan_suppressions(examples.Skynet.sum)
	cam_fail_on_sanitizer_report(examples.Skynet.sum)
endif()

# ---------------------------------------------------------------- agents of the examples with a window
# Tested without their window, so with no display; built even without the programs (BUILD_EXAMPLES): they need only
# the core.
function(cam_add_window_agents p_example p_folder p_source)
	cam_add_doctest(${p_example} cam_example_${p_source} ${p_source}.cpp)
	target_include_directories(cam_example_${p_source} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../../${p_folder})
	set_tests_properties(examples.${p_example} PROPERTIES TIMEOUT 60)
	cam_fail_on_sanitizer_report(examples.${p_example})
endfunction()
cam_add_window_agents(GameOfLife 13-game-of-life game_of_life)
cam_add_window_agents(PredatorPrey 14-predator-prey predator_prey)
cam_add_window_agents(Explorers 15-explorers explorers)
cam_add_window_agents(FirePatrol 16-fire-patrol fire_patrol)
cam_add_window_agents(Flock 18-flock flock)

# ---------------------------------------------------------------- usages
# The short usages that the reference quotes (Examples/usages)
set(CAM_USAGES ${CMAKE_CURRENT_LIST_DIR}/../../usages)
cam_add_doctest(usages cam_example_usages ${CAM_USAGES}/adapter.cpp ${CAM_USAGES}/agent.cpp ${CAM_USAGES}/agent_id.cpp
	${CAM_USAGES}/agent_types.cpp ${CAM_USAGES}/aggregate_exception.cpp ${CAM_USAGES}/environment.cpp
	${CAM_USAGES}/environment_network.cpp ${CAM_USAGES}/grid.cpp ${CAM_USAGES}/message.cpp ${CAM_USAGES}/space.cpp
	${CAM_USAGES}/transport.cpp ${CAM_USAGES}/transport_types.cpp)
set_tests_properties(examples.usages PROPERTIES TIMEOUT 60)
cam_fail_on_sanitizer_report(examples.usages)

# The two processes of the network example, on the machine bus of the test (PeerProcess.hpp of the test support)
if (TARGET Network)
	cam_add_doctest(Network cam_example_network network.cpp)
	target_link_libraries(cam_example_network CPPActressMAS::test_support)
	target_compile_definitions(cam_example_network PRIVATE CAM_NETWORK_PROGRAM="$<TARGET_FILE:Network>")
	add_dependencies(cam_example_network Network)
	set_tests_properties(examples.Network PROPERTIES TIMEOUT 60)
	cam_fail_on_sanitizer_report(examples.Network)
endif()

# The host of the wanderers for 40 turns, in a namespace of its own: its four environments run their wanderers in
# parallel
if (TARGET Wanderers)
	add_test(NAME examples.Wanderers COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:Wanderers> --turns 40 wanderers-example)
	set_tests_properties(examples.Wanderers PROPERTIES LABELS examples
		PASS_REGULAR_EXPRESSION "ready[^$]*zone-1: 3 wanderers[^$]*zone-2: 3 wanderers[^$]*zone-3: 3 wanderers[^$]*zone-4: 3 wanderers" TIMEOUT 60)
	cam_apply_tsan_suppressions(examples.Wanderers)
	cam_fail_on_sanitizer_report(examples.Wanderers)
	# Started from the scenario of the example: its three zones and their wanderers, and no fourth zone
	add_test(NAME examples.Wanderers.scenario
		COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:Wanderers> --turns 40 --scenario ${CMAKE_CURRENT_LIST_DIR}/../../17-wanderers/three-zones.json wanderers-scenario-example)
	set_tests_properties(examples.Wanderers.scenario PROPERTIES LABELS examples
		PASS_REGULAR_EXPRESSION "ready[^$]*zone-1: 2 wanderers[^$]*zone-2: 2 wanderers[^$]*zone-3: 2 wanderers" FAIL_REGULAR_EXPRESSION "zone-4" TIMEOUT 60)
	cam_apply_tsan_suppressions(examples.Wanderers.scenario)
	cam_fail_on_sanitizer_report(examples.Wanderers.scenario)
	# A scenario that is not there: its reason and the exit code 2, before any environment
	add_test(NAME examples.Wanderers.bad_scenario
		COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:Wanderers> --scenario ${CMAKE_CURRENT_BINARY_DIR}/no-such-scenario.json wanderers-bad-scenario)
	set_tests_properties(examples.Wanderers.bad_scenario PROPERTIES LABELS examples
		PASS_REGULAR_EXPRESSION "cannot read the scenario [^$]*no-such-scenario.json[^$]*cam: exit code 2" FAIL_REGULAR_EXPRESSION "ready" TIMEOUT 60)
	# A wanderer whose saved state has a field of the wrong type: the same, not a crash
	add_test(NAME examples.Wanderers.bad_state
		COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:Wanderers> --scenario ${CMAKE_CURRENT_LIST_DIR}/bad_state.json wanderers-bad-state)
	set_tests_properties(examples.Wanderers.bad_state PROPERTIES LABELS examples
		PASS_REGULAR_EXPRESSION "bad_state.json is not a scenario: [^$]*must be number[^$]*cam: exit code 2" FAIL_REGULAR_EXPRESSION "ready" TIMEOUT 60)
endif()
# Needs a broker (CAM_MQTT_HOST, CAM_MQTT_PORT), as network.mqtt: skipped without one; never while network.mqtt stops it
if (TARGET AdapterMqtt)
	add_test(NAME examples.AdapterMqtt COMMAND $<TARGET_FILE:AdapterMqtt>)
	set_tests_properties(examples.AdapterMqtt PROPERTIES LABELS "examples;network;mqtt" SKIP_RETURN_CODE 77
		PASS_REGULAR_EXPRESSION "station 07 setpoint: 32\noperator answer: [^\n]*supervised" TIMEOUT 60
		RESOURCE_LOCK mqtt-broker)
	cam_apply_tsan_suppressions(examples.AdapterMqtt)
	cam_fail_on_sanitizer_report(examples.AdapterMqtt)
endif()
# The REST adapter on a free port of 127.0.0.1: no service needed
if (TARGET Adapter)
	add_test(NAME examples.Adapter COMMAND $<TARGET_FILE:Adapter>)
	set_tests_properties(examples.Adapter PROPERTIES LABELS "examples;rest"
		PASS_REGULAR_EXPRESSION "station 07 setpoint: 32\noperator answer: [^\n]*supervised[^\n]*\nagents: supervisor" TIMEOUT 60)
	cam_apply_tsan_suppressions(examples.Adapter)
	cam_fail_on_sanitizer_report(examples.Adapter)
endif()

# Each test of this folder gets its own rendezvous folder of the machine bus (CamTests.cmake)
if (COMMAND cam_isolate_machine_bus)
	cam_isolate_machine_bus()
endif()
