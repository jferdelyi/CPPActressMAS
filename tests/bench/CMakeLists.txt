# Benchmarks: same workloads and same measured scope as the C# v3.1 E30 benchmarks, atomic counters, steady_clock in microseconds,
# a deterministic variant (--sequential), linked to the static library. Built with -DBUILD_BENCH=ON,
# normally through the "bench" preset (-O3 -DNDEBUG, no -march=native, no -flto).
# Examples/tests/iso/ports/ holds the faithful ports of the C# benchmarks; these are the measurement copies.

get_target_property(l_core_type CPPActressMAS TYPE)
if (NOT l_core_type STREQUAL "STATIC_LIBRARY")
	message(FATAL_ERROR "tests/bench/ measures the static core: configure with -DBUILD_SHARED_LIBS=OFF")
endif()

# The warnings of the project (CAM_WARNING_OPTIONS, root CMakeLists.txt)
add_compile_options(${CAM_WARNING_OPTIONS})

function(cam_add_bench p_name)
	add_executable(bench_${p_name} ${CMAKE_CURRENT_LIST_DIR}/${p_name}.cpp)
	target_include_directories(bench_${p_name} PRIVATE ${CMAKE_CURRENT_LIST_DIR})
	target_link_libraries(bench_${p_name} CPPActressMAS::CPPActressMAS)
	# With CAM_MIMALLOC, the benchmarks run on mimalloc: to compare with a build without it
	if (CAM_MIMALLOC)
		target_link_libraries(bench_${p_name} CPPActressMAS_mimalloc)
	endif()
endfunction()

cam_add_bench(PingPong)
cam_add_bench(PingPongPairs)
cam_add_bench(Skynet)
cam_add_bench(SkynetNumeric)
# Wolf, Sheep and Grass and Flockers of Antelmi et al. (ABM_Comparison), 1 000 to 128 000 agents
cam_add_bench(Wsg)
cam_add_bench(Flockers)
# The same models with the grid of the framework (Grid.h) instead of a map kept by hand, as in the C#
cam_add_bench(WsgGrid)
cam_add_bench(FlockersGrid)
# Birds in a plane (Plane.h): the guard of a look against a search among all the agents (perf.scaling.Plane)
cam_add_bench(Plane)
# Agents added and removed at every turn: the guard of their cost against a complexity regression (perf.scaling.Churn)
cam_add_bench(Churn)
# One kind of work per run: the parts of a turn, one by one (the list is at the top of the file)
cam_add_bench(Turns)
# Micro-benchmark of the envelope codecs (encode, decode, bytes on the wire), linked to the core only.
cam_add_bench(Envelope)

# End-to-end transport benchmark: round trips through the directory between two environments, over the transports
# of this build (loopback always, mqtt and zenoh with their options): two nodes of this process, one shared transport
# (--shared), or the pong in another process (--peer, --peer-command). Linked to the core of the transports
# (one registry of the schemes): the static core, as the other benchmarks.
add_executable(bench_Transport ${CMAKE_CURRENT_LIST_DIR}/Transport.cpp)
target_include_directories(bench_Transport PRIVATE ${CMAKE_CURRENT_LIST_DIR} ${CMAKE_CURRENT_LIST_DIR}/../support)
target_link_libraries(bench_Transport CPPActressMAS_transports cam_core_internal)

# Smoke tests (label perf): the benchmarks run once and their invariant is checked, behind CAM_RUN_CHECKED (an error
# exit code fails them). Not a measurement.
if (CAM_BUILD_TESTS)
	add_test(NAME perf.smoke.Skynet COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:bench_Skynet>)
	set_tests_properties(perf.smoke.Skynet PROPERTIES LABELS perf PASS_REGULAR_EXPRESSION "Sum = 49995000" TIMEOUT 300)
	add_test(NAME perf.smoke.SkynetNumeric COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:bench_SkynetNumeric>)
	set_tests_properties(perf.smoke.SkynetNumeric PROPERTIES LABELS perf PASS_REGULAR_EXPRESSION "Long Sum = 199990000" TIMEOUT 300)
	add_test(NAME perf.smoke.PingPong COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:bench_PingPong> --sequential --turns 100 --trials 1)
	set_tests_properties(perf.smoke.PingPong PROPERTIES LABELS perf PASS_REGULAR_EXPRESSION "msg/ms" TIMEOUT 300)
	add_test(NAME perf.smoke.Transport COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:bench_Transport> --transport loopback --pings 50 --trials 1)
	set_tests_properties(perf.smoke.Transport PROPERTIES LABELS perf PASS_REGULAR_EXPRESSION "msg/ms" TIMEOUT 300)
	add_test(NAME perf.smoke.Transport.Shared COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:bench_Transport> --transport loopback --shared --pings 50 --trials 1)
	set_tests_properties(perf.smoke.Transport.Shared PROPERTIES LABELS perf PASS_REGULAR_EXPRESSION "msg/ms" TIMEOUT 300)
	set(l_transport_smokes perf.smoke.Transport perf.smoke.Transport.Shared)
	if (CAM_TRANSPORT_ZENOH)
		# The pong in another process (this program with --serve), on 127.0.0.1:17411
		add_test(NAME perf.smoke.Transport.ZenohPeer
			COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:bench_Transport> --transport zenoh --port 17411 --peer --pings 50 --trials 2)
		set_tests_properties(perf.smoke.Transport.ZenohPeer PROPERTIES LABELS "perf;network;zenoh" PASS_REGULAR_EXPRESSION "msg/ms" TIMEOUT 300)
		list(APPEND l_transport_smokes perf.smoke.Transport.ZenohPeer)
	endif()
	add_test(NAME perf.smoke.Envelope COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:bench_Envelope> --count 2000)
	set_tests_properties(perf.smoke.Envelope PROPERTIES LABELS perf PASS_REGULAR_EXPRESSION "json content=1024 encode_ns" TIMEOUT 300)
	# The sum of Skynet is N(N - 1) / 2 for N agents, whatever their number
	add_test(NAME perf.smoke.Skynet.N1000 COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:bench_Skynet> --agents 1000)
	set_tests_properties(perf.smoke.Skynet.N1000 PROPERTIES LABELS perf PASS_REGULAR_EXPRESSION "Sum = 499500\n" TIMEOUT 300)
	add_test(NAME perf.smoke.Skynet.N50000 COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:bench_Skynet> --agents 50000)
	set_tests_properties(perf.smoke.Skynet.N50000 PROPERTIES LABELS perf PASS_REGULAR_EXPRESSION "Sum = 1249975000\n" TIMEOUT 300)
	# PingPong by pairs ends with exactly pairs * messages messages, in both modes
	add_test(NAME perf.smoke.PingPongPairs COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:bench_PingPongPairs> --trials 1)
	set_tests_properties(perf.smoke.PingPongPairs PROPERTIES LABELS perf PASS_REGULAR_EXPRESSION "Trial 1\n50000 msg\n" TIMEOUT 300)
	add_test(NAME perf.smoke.PingPongPairs.Sequential
		COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:bench_PingPongPairs> --sequential --pairs 7 --messages 10 --trials 1)
	set_tests_properties(perf.smoke.PingPongPairs.Sequential PROPERTIES LABELS perf PASS_REGULAR_EXPRESSION "Trial 1\n70 msg\n" TIMEOUT 300)
	# The models of Antelmi et al. run their 200 turns; the birds of Flockers are never lost. Each writes world-state.txt
	# into its own folder, as the C#.
	foreach (l_model IN ITEMS Wsg Flockers WsgGrid FlockersGrid)
		file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/${l_model})
		add_test(NAME perf.smoke.${l_model} COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:bench_${l_model}>
			WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/${l_model})
	endforeach()
	set_tests_properties(perf.smoke.Wsg PROPERTIES LABELS perf PASS_REGULAR_EXPRESSION "Turn 200: [0-9]+ wolves, [0-9]+ sheeps\n" TIMEOUT 300)
	# Same seed, same draws: the populations that Wsg gives
	set_tests_properties(perf.smoke.WsgGrid PROPERTIES LABELS perf PASS_REGULAR_EXPRESSION "Turn 200: 3 wolves, 860 sheeps\n" TIMEOUT 300)
	set_tests_properties(perf.smoke.Flockers perf.smoke.FlockersGrid PROPERTIES LABELS perf PASS_REGULAR_EXPRESSION "Turn 200: 1000 ants\n" TIMEOUT 300)
	# Churn ends with its spawners and the children of their last action
	add_test(NAME perf.smoke.Churn COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:bench_Churn> --agents 100)
	set_tests_properties(perf.smoke.Churn PROPERTIES LABELS perf PASS_REGULAR_EXPRESSION "^200 agents\n" TIMEOUT 300)
	add_test(NAME perf.smoke.Plane COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:bench_Plane> --agents 200)
	set_tests_properties(perf.smoke.Plane PROPERTIES LABELS perf PASS_REGULAR_EXPRESSION "^200 birds\n" TIMEOUT 300)
	# What the agents of Turns count does not depend on the mode. 100 agents on a grid of 10 by 10 have 684
	# neighbours in all
	foreach (l_case IN ITEMS "light 1900" "uneven 1900" "perception 12996" "random 1900" "births 100" "broadcast 1782"
		"many 90000" "item 1800" "shared 1900" "stop 1045" "filter 20900")
		separate_arguments(l_words UNIX_COMMAND "${l_case}")
		list(GET l_words 0 l_work)
		list(GET l_words 1 l_count)
		foreach (l_option IN ITEMS sequential random)
			add_test(NAME perf.smoke.Turns.${l_work}.${l_option}
				COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:bench_Turns> ${l_work} --agents 100 --${l_option})
			list(APPEND l_turns_smokes perf.smoke.Turns.${l_work}.${l_option})
			set_tests_properties(perf.smoke.Turns.${l_work}.${l_option} PROPERTIES LABELS perf PASS_REGULAR_EXPRESSION "^${l_count} counted\n" TIMEOUT 300)
		endforeach()
		add_test(NAME perf.smoke.Turns.${l_work} COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:bench_Turns> ${l_work} --agents 100)
		list(APPEND l_turns_smokes perf.smoke.Turns.${l_work})
		set_tests_properties(perf.smoke.Turns.${l_work} PROPERTIES LABELS perf PASS_REGULAR_EXPRESSION "^${l_count} counted\n" TIMEOUT 300)
	endforeach()
	# In parallel, whoever looks and whoever is told count the same levels
	foreach (l_work IN ITEMS look watch)
		add_test(NAME perf.smoke.Turns.${l_work} COMMAND ${CAM_RUN_CHECKED} $<TARGET_FILE:bench_Turns> ${l_work}:10:50 --agents 100)
		list(APPEND l_turns_smokes perf.smoke.Turns.${l_work})
		set_tests_properties(perf.smoke.Turns.${l_work} PROPERTIES LABELS perf PASS_REGULAR_EXPRESSION "^9000 counted\n" TIMEOUT 300)
	endforeach()
	cam_fail_on_sanitizer_report(${l_turns_smokes} perf.smoke.Skynet perf.smoke.Skynet.N1000 perf.smoke.Skynet.N50000 perf.smoke.SkynetNumeric perf.smoke.PingPong
		perf.smoke.PingPongPairs perf.smoke.PingPongPairs.Sequential perf.smoke.Wsg perf.smoke.Flockers perf.smoke.WsgGrid perf.smoke.FlockersGrid perf.smoke.Churn perf.smoke.Plane ${l_transport_smokes}
		perf.smoke.Envelope)

	# Growth with the number of agents (label perf), whatever the machine: four times the agents of Churn in less than
	# eight times the time. A linear cost gives about 4; removals that search every agent added in the turn give about
	# 16. Not under a sanitizer, which changes the costs; run alone.
	add_executable(cam_bench_scaling ${CMAKE_CURRENT_LIST_DIR}/scaling.cpp)
	if (NOT CAM_SANITIZER)
		add_test(NAME perf.scaling.Churn COMMAND cam_bench_scaling 8 5 -- $<TARGET_FILE:bench_Churn> --agents 2000)
		set_tests_properties(perf.scaling.Churn PROPERTIES LABELS perf RUN_SERIAL ON TIMEOUT 900)
		# The same for birds in a plane, each one with as many others around it: 16 if a look read them all
		add_test(NAME perf.scaling.Plane COMMAND cam_bench_scaling 8 5 -- $<TARGET_FILE:bench_Plane> --sequential --turns 20 --agents 4000)
		set_tests_properties(perf.scaling.Plane PROPERTIES LABELS perf RUN_SERIAL ON TIMEOUT 900)
	endif()

	# Faster than the C# (label perf): a benchmark runs 10 times and the median of its runs is compared with the median
	# of its C# original measured on the same machine (CAM_BENCH_REFERENCE, written by Examples/tests/tools/csharp-ref
	# benchref); skipped without that reference. Run alone, so that no other test shares the machine.
	add_executable(cam_bench_compare ${CMAKE_CURRENT_LIST_DIR}/compare.cpp)
	target_include_directories(cam_bench_compare PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../support)
	function(cam_add_bench_comparison p_name p_program)
		add_test(NAME perf.vs_csharp.${p_name} COMMAND cam_bench_compare ${p_name} 10 -- $<TARGET_FILE:bench_${p_program}> ${ARGN})
		set_tests_properties(perf.vs_csharp.${p_name} PROPERTIES LABELS perf SKIP_RETURN_CODE 77 RUN_SERIAL ON TIMEOUT 1800)
	endfunction()
	cam_add_bench_comparison(Skynet Skynet)
	cam_add_bench_comparison(SkynetNumeric SkynetNumeric)
	cam_add_bench_comparison(PingPong PingPong)
	cam_add_bench_comparison(PingPongSequential PingPong --sequential)
	cam_add_bench_comparison(PingPongPairs PingPongPairs)
	cam_add_bench_comparison(PingPongPairsSequential PingPongPairs --sequential)
	cam_add_bench_comparison(Wsg Wsg)
	cam_add_bench_comparison(Flockers Flockers)

	# The comparison tool on fixture references: skipped without a reference, then each verdict on small runs
	set(l_fixtures ${CMAKE_CURRENT_LIST_DIR}/fixtures)
	add_test(NAME perf.compare.skip COMMAND cam_bench_compare Skynet 2 -- $<TARGET_FILE:bench_Skynet> --sequential --agents 100)
	set_tests_properties(perf.compare.skip PROPERTIES LABELS perf ENVIRONMENT "CAM_BENCH_REFERENCE=" PASS_REGULAR_EXPRESSION "SKIP no C# reference")
	foreach (l_case IN ITEMS "slow|\nfaster than the C#" "fast|FAIL not faster than the C#")
		string(REPLACE "|" ";" l_parts "${l_case}")
		list(GET l_parts 0 l_reference)
		list(GET l_parts 1 l_expected)
		# A "faster" verdict exits with 0, behind CAM_RUN_CHECKED; a "not faster" one exits with 1, as expected
		set(l_runner)
		if (l_reference STREQUAL "slow")
			set(l_runner ${CAM_RUN_CHECKED})
		endif()
		add_test(NAME perf.compare.time_${l_reference}
			COMMAND ${l_runner} $<TARGET_FILE:cam_bench_compare> Skynet 3 -- $<TARGET_FILE:bench_Skynet> --sequential --agents 100)
		add_test(NAME perf.compare.throughput_${l_reference}
			COMMAND ${l_runner} $<TARGET_FILE:cam_bench_compare> PingPongSequential 2 -- $<TARGET_FILE:bench_PingPong> --sequential --turns 3000
				--trials 3)
		set_tests_properties(perf.compare.time_${l_reference} perf.compare.throughput_${l_reference} PROPERTIES LABELS perf
			ENVIRONMENT "CAM_BENCH_REFERENCE=${l_fixtures}/reference-${l_reference}.txt" PASS_REGULAR_EXPRESSION "${l_expected}" TIMEOUT 300)
	endforeach()
	cam_fail_on_sanitizer_report(perf.compare.skip perf.compare.time_slow perf.compare.time_fast perf.compare.throughput_slow
		perf.compare.throughput_fast)
endif()

# Each test of this folder gets its own rendezvous folder of the machine bus (tests/CMakeLists.txt)
if (COMMAND cam_isolate_machine_bus)
	cam_isolate_machine_bus()
endif()
