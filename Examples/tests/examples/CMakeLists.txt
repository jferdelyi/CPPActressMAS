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

# The rewritten examples whose output is the same at each run
cam_add_approval(Hello OFF)
# Of the ports, only Serialization is deterministic: the others draw at random or run in parallel, and their lines
# change from one run to the next.
cam_add_approval(Serialization OFF)
if (TARGET Skynet)
	add_test(NAME examples.Skynet.sum COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:Skynet>)
	set_tests_properties(examples.Skynet.sum PROPERTIES LABELS examples PASS_REGULAR_EXPRESSION "Sum 49995000" TIMEOUT 300)
	cam_apply_tsan_suppressions(examples.Skynet.sum)
	cam_fail_on_sanitizer_report(examples.Skynet.sum)
endif()

# ---------------------------------------------------------------- agents of the examples with a window
# Tested without their window, so with no display; built even without the programs (BUILD_EXAMPLES): they need only
# the core.
cam_add_doctest(GameOfLife cam_example_game_of_life game_of_life.cpp)
target_include_directories(cam_example_game_of_life PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../../13-game-of-life)
cam_fail_on_sanitizer_report(examples.GameOfLife)

# ---------------------------------------------------------------- corrected behaviour
# The "fixed" mode of an example corrects the bugs of the C#: on the scenarios of the C# it matches the same oracles
# (iso/); where a bug is reached, it is checked alone. The patterns stay linear: CTest matches them with backtracking,
# and "(.|\n)*" repeated blows up on the whole output.
function(cam_add_example_oracle p_example)
	cmake_parse_arguments(PARSE_ARGV 1 l "" "NAME;ORACLE" "")
	if (TARGET ${p_example})
		add_test(NAME examples.${l_NAME}
			COMMAND cam_iso_check ${CMAKE_CURRENT_LIST_DIR}/../iso/rules/${l_ORACLE}.rules ${CMAKE_CURRENT_LIST_DIR}/../iso/oracles/${l_ORACLE}.txt
				-- $<TARGET_FILE:${p_example}> ${l_UNPARSED_ARGUMENTS}
			WORKING_DIRECTORY $<TARGET_FILE_DIR:${p_example}>)
		set_tests_properties(examples.${l_NAME} PROPERTIES LABELS examples TIMEOUT 300)
		cam_apply_tsan_suppressions(examples.${l_NAME})
	endif()
endfunction()
cam_add_example_oracle(Exemple4 NAME Exemple4.fixed.oracle ORACLE Agents4 fixed)
cam_add_example_oracle(BDI NAME BDI.fixed.oracle ORACLE BDI 120 0 fixed)
if (TARGET Exemple4)
	add_test(NAME examples.Exemple4.fixed COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:Exemple4> fixed)
	set_tests_properties(examples.Exemple4.fixed PROPERTIES LABELS examples TIMEOUT 120
		PASS_REGULAR_EXPRESSION "Agent a5 turn 3 index 3" FAIL_REGULAR_EXPRESSION "turn 4")
	cam_fail_on_sanitizer_report(examples.Exemple4.fixed)
endif()
if (TARGET MultipleMessages)
	add_test(NAME examples.MultipleMessages.fixed COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:MultipleMessages> fixed)
	set_tests_properties(examples.MultipleMessages.fixed PROPERTIES LABELS examples TIMEOUT 120
		PASS_REGULAR_EXPRESSION "\\[Manager\\]: Worker[0-9] replying" FAIL_REGULAR_EXPRESSION "out of range|Exception")
	cam_fail_on_sanitizer_report(examples.MultipleMessages.fixed)
endif()
if (TARGET BDI)
	add_test(NAME examples.BDI.fixed_adjacent COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:BDI> 120 0 fixed-adjacent)
	set_tests_properties(examples.BDI.fixed_adjacent PROPERTIES LABELS examples TIMEOUT 120
		PASS_REGULAR_EXPRESSION "fire-out\n\t\\[terrain -> patrol\\]: percepts 3 0 0 0" FAIL_REGULAR_EXPRESSION "out of range")
	cam_fail_on_sanitizer_report(examples.BDI.fixed_adjacent)
endif()

# ---------------------------------------------------------------- features of the C++ port
# The examples without a C# original (Examples/Features) run and report what they measure.
if (TARGET TransportRoundTrip)
	# Without protocol (the loopback of the process, without configuration), then with the loopback named
	add_test(NAME examples.TransportRoundTrip COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:TransportRoundTrip> 50)
	add_test(NAME examples.TransportRoundTrip.loopback COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:TransportRoundTrip> 50 loopback)
	foreach (l_test examples.TransportRoundTrip examples.TransportRoundTrip.loopback)
		set_tests_properties(${l_test} PROPERTIES LABELS examples PASS_REGULAR_EXPRESSION "50 round trips in" TIMEOUT 120)
		cam_apply_tsan_suppressions(${l_test})
		cam_fail_on_sanitizer_report(${l_test})
	endforeach()
endif()
if (TARGET SharedText)
	add_test(NAME examples.SharedText COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:SharedText> 10 4)
	set_tests_properties(examples.SharedText PROPERTIES LABELS examples PASS_REGULAR_EXPRESSION "cam::Text [^\n]* 40960 characters received"
		FAIL_REGULAR_EXPRESSION "MISSING" TIMEOUT 120)
	cam_apply_tsan_suppressions(examples.SharedText)
	cam_fail_on_sanitizer_report(examples.SharedText)
endif()
if (TARGET AskReply)
	add_test(NAME examples.AskReply COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:AskReply>)
	set_tests_properties(examples.AskReply PROPERTIES LABELS examples PASS_REGULAR_EXPRESSION "3 replies, 1 timeout, 1 unknown destination"
		TIMEOUT 60)
	cam_apply_tsan_suppressions(examples.AskReply)
	cam_fail_on_sanitizer_report(examples.AskReply)
endif()
if (TARGET AdminProbe)
	add_test(NAME examples.AdminProbe COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:AdminProbe>)
	set_tests_properties(examples.AdminProbe PROPERTIES LABELS examples
		PASS_REGULAR_EXPRESSION "environment site [^\n]*, parallel, 3 agents[^$]*sensor-1: observables [^$]*1 environment\\(s\\) looked at" TIMEOUT 60)
	cam_apply_tsan_suppressions(examples.AdminProbe)
	cam_fail_on_sanitizer_report(examples.AdminProbe)
endif()
# The host of the toy for 40 turns, in a namespace of its own: its four environments run their wanderers in parallel
if (TARGET Wanderers)
	add_test(NAME examples.Wanderers COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:Wanderers> --turns 40 toy-example)
	set_tests_properties(examples.Wanderers PROPERTIES LABELS examples
		PASS_REGULAR_EXPRESSION "ready[^$]*zone-1: 3 wanderers[^$]*zone-2: 3 wanderers[^$]*zone-3: 3 wanderers[^$]*zone-4: 3 wanderers" TIMEOUT 60)
	cam_apply_tsan_suppressions(examples.Wanderers)
	cam_fail_on_sanitizer_report(examples.Wanderers)
	# Started from the scenario of the example: its three zones and their wanderers, and no fourth zone
	add_test(NAME examples.Wanderers.scenario
		COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:Wanderers> --turns 40 --scenario ${CMAKE_CURRENT_LIST_DIR}/../../Toy/three-zones.json toy-scenario-example)
	set_tests_properties(examples.Wanderers.scenario PROPERTIES LABELS examples
		PASS_REGULAR_EXPRESSION "ready[^$]*zone-1: 2 wanderers[^$]*zone-2: 2 wanderers[^$]*zone-3: 2 wanderers" FAIL_REGULAR_EXPRESSION "zone-4" TIMEOUT 60)
	cam_apply_tsan_suppressions(examples.Wanderers.scenario)
	cam_fail_on_sanitizer_report(examples.Wanderers.scenario)
	# A scenario that is not there: its reason and the exit code 2, before any environment
	add_test(NAME examples.Wanderers.bad_scenario
		COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:Wanderers> --scenario ${CMAKE_CURRENT_BINARY_DIR}/no-such-scenario.json toy-bad-scenario)
	set_tests_properties(examples.Wanderers.bad_scenario PROPERTIES LABELS examples
		PASS_REGULAR_EXPRESSION "cannot read the scenario [^$]*no-such-scenario.json[^$]*cam: exit code 2" FAIL_REGULAR_EXPRESSION "ready" TIMEOUT 60)
endif()
# Needs a broker (CAM_MQTT_HOST, CAM_MQTT_PORT), as network.mqtt: skipped without one; never while network.mqtt stops it
if (TARGET MqttAdapter)
	add_test(NAME examples.MqttAdapter COMMAND $<TARGET_FILE:MqttAdapter>)
	set_tests_properties(examples.MqttAdapter PROPERTIES LABELS "examples;network;mqtt" SKIP_RETURN_CODE 77
		PASS_REGULAR_EXPRESSION "station 07 setpoint: 32\noperator answer: [^\n]*supervised" TIMEOUT 60
		RESOURCE_LOCK mqtt-broker)
	cam_apply_tsan_suppressions(examples.MqttAdapter)
	cam_fail_on_sanitizer_report(examples.MqttAdapter)
endif()
# The REST adapter on a free port of 127.0.0.1: no service needed
if (TARGET RestAdapter)
	add_test(NAME examples.RestAdapter COMMAND $<TARGET_FILE:RestAdapter>)
	set_tests_properties(examples.RestAdapter PROPERTIES LABELS "examples;rest"
		PASS_REGULAR_EXPRESSION "station 07 setpoint: 32\noperator answer: [^\n]*supervised[^\n]*\nagents: supervisor" TIMEOUT 60)
	cam_apply_tsan_suppressions(examples.RestAdapter)
	cam_fail_on_sanitizer_report(examples.RestAdapter)
endif()

# Each test of this folder gets its own rendezvous folder of the machine bus (CamTests.cmake)
if (COMMAND cam_isolate_machine_bus)
	cam_isolate_machine_bus()
endif()
