# Unit tests: the pieces of the library alone, one doctest program each (label unit). Their data are under vectors/:
# envelope/<codec>/v1, the binary vectors of the envelope codecs (CAM_WRITE_VECTORS=1 in the environment writes them
# again), rng/, the series of the seeded System.Random of .NET and the turn orders of the C#, and order/, the order of a
# ConcurrentDictionary of .NET, produced by Examples/tests/tools/csharp-ref.
set(CAM_TEST_TYPE unit)

cam_add_doctest(smoke cam_tests smoke.cpp)

# Transport layer without any environment: codec (round trips, binary vectors, malformed input) and Endpoint
# (sequences, deduplication, reordering, overflows, counters). The ActressMAS wire codec is checked against the bytes
# captured from the C# code.
cam_add_doctest(transport cam_transport_tests envelope_codec.cpp endpoint.cpp actressmas_codec.cpp)
target_compile_definitions(cam_transport_tests PRIVATE CAM_VECTORS_DIR="${CMAKE_CURRENT_LIST_DIR}/vectors")

# Environment::connect(): the network kept by the environment, the transports compiled in, a custom factory, the shared
# loopback of a namespace, and the URLs the facade still reads.
cam_add_doctest(connect cam_connect_tests connect.cpp)
# The registry of the schemes: a transport joins the core by registering its scheme. Links no transport library.
cam_add_doctest(transport_registry cam_transport_registry_tests transport_registry.cpp)
# The transport a URL shares in the process: the same for the same endpoints, whatever the empty values of their lists.
# Registers the scheme zenoh on the loopback, so alone in its program.
cam_add_doctest(meeting_point cam_meeting_point_tests meeting_point.cpp)

# The network of an environment: defaults, the URL and the configuration of each protocol, the role of Zenoh, refusals.
cam_add_doctest(network_config cam_network_config_tests network_config.cpp)

# Queue of the agent messages: arrival order, several producers at once, nodes recycled per thread.
cam_add_doctest(mpsc_queue cam_mpsc_queue_tests mpsc_queue.cpp)

# Blocks recycled per thread: reuse, release from another thread, threads that end, arrays.
cam_add_doctest(recycling_allocator cam_recycling_allocator_tests recycling_allocator.cpp)

# A program linked to mimalloc (CAM_MIMALLOC): its memory and the one of the core come from it, a run gives the same.
if (CAM_MIMALLOC)
	cam_add_doctest(mimalloc cam_mimalloc_tests mimalloc.cpp)
	target_link_libraries(cam_mimalloc_tests CPPActressMAS_mimalloc)
endif()

# Pointer to a message with its counter inside: copies, moves, kept messages, release across threads.
cam_add_doctest(content cam_content_tests content.cpp)
cam_add_doctest(message_pointer cam_message_pointer_tests message_pointer.cpp)

# Identifier of an agent: size, capacity, literals, comparisons, hash, stream, JSON.
cam_add_doctest(agent_id cam_agent_id_tests agent_id.cpp)

# Removal of agents: deferred to the turn boundary during a turn, at once outside a turn.
cam_add_doctest(removal cam_removal_tests removal.cpp)

# The searches that keep an index or skip a copy: the agents added in the turn, the names, random_agent.
cam_add_doctest(agent_search cam_agent_search_tests agent_search.cpp)

# What an agent sees of the others, as the observables of the C#.
cam_add_doctest(observables cam_observables_tests observables.cpp)

# The turn loop, as the C#: the exceptions of the agents, raw in the Sequential modes, together at the end of the turn in
# Parallel mode; the setup alone at the first turn of an agent, or in the same turn as its first action.
cam_add_doctest(turns cam_turns_tests turns.cpp)

# The turns of a Parallel environment: every living agent once per turn, a slow one that holds back no other, the
# exceptions.
cam_add_doctest(parallel_turns cam_parallel_turns_tests parallel_turns.cpp)

# The order of the agents, the one of their addition, in every mode: all_agents, the filtered agents, random_agent,
# the perception and the exceptions of a turn.
cam_add_doctest(parallel_order cam_parallel_order_tests parallel_order.cpp)

# Delivery and turn semantics: the order of the messages of one sender, agents and messages from another thread while
# the environment runs, a shared read-only JSON content, and the turn loop of the C# manual.
cam_add_doctest(delivery cam_delivery_tests delivery.cpp)

# A request from outside the agents (Environment::ask): the reply resolves its future; or UnknownDestination at once,
# Timeout at the deadline, Cancelled when the environment ends; requests from several threads at once.
cam_add_doctest(ask cam_ask_tests ask.cpp)
# The door of an environment (answer, answer_by): what is not declared is refused, and so is a client that writes to an
# agent; the adapter of a client writes back to an agent that wrote to it.
cam_add_doctest(requests cam_requests_tests requests.cpp)

# An environment with no agent (EnvironmentConfig::m_stop_if_empty): it ends by default; with the option off, it runs no
# turn and sleeps until an agent, a request or its reply arrives; stop() ends it.
cam_add_doctest(idle cam_idle_tests idle.cpp)

# A pause (Environment::pause, resume, step): asked from any thread, it holds the simulation at its next turn boundary;
# step(n) runs n turns then holds again; stop() ends a paused simulation; an empty one ends or waits as without a pause.
cam_add_doctest(pause cam_pause_tests pause.cpp)

# The administration channel (cam-admin, read only): what an environment is, its agents, one agent with its observables
# and saved state; the errors; the answer in the encoding of the request; reading changes nothing.
cam_add_doctest(admin cam_admin_tests admin.cpp)

# A simulation in the background (Environment::start_in_background, Run), and the lines of print().
cam_add_doctest(background cam_background_tests background.cpp)

# The draws of a simulation (Random): their bounds, the same ones for the same seed, a series per thread.
cam_add_doctest(random cam_random_tests random.cpp)

# A value that the agents share (Environment::share, Agent::shared, change): when a change is read, from the agents and
# from outside, and nothing lost.
cam_add_doctest(share cam_share_tests share.cpp)

# What the agents show and see: when a view is seen, by whom, from a loop, by an id and from outside, and who leaves.
cam_add_doctest(look cam_look_tests look.cpp)

# What an agent is told of the others (Agent::watch): when, of whom, until when, and at random against what it sees.
cam_add_doctest(watch cam_watch_tests watch.cpp)

# The agents of a grid (Grid.h): who stands where, the cells taken and left, the ground, the pictures; then what is of a
# Parallel turn alone.
cam_add_doctest(grid cam_grid_tests grid.cpp)
cam_add_doctest(grid_parallel cam_grid_parallel_tests grid_parallel.cpp)

# What every space does, whatever its geometry (Space.h, Plane.h): the same tests for a grid, a plane and the hexagons of
# the usages, against a model that reads the list of all the agents; then the same in Parallel turns.
cam_add_doctest(space cam_space_tests space.cpp)
cam_add_doctest(space_parallel cam_space_parallel_tests space_parallel.cpp)
foreach (l_target IN ITEMS cam_space_tests cam_space_parallel_tests)
	target_include_directories(${l_target} PRIVATE ${PROJECT_SOURCE_DIR}/Examples/usages)
endforeach ()

# What an agent waits for (Agent::ask, after, turn): the replies of others, or a number of turns.
cam_add_doctest(ask_agents cam_ask_agents_tests ask_agents.cpp)

# Environments that find each other: wait_for_environment, find_environment, and a move that did not take place.
cam_add_doctest(meeting cam_meeting_tests meeting.cpp)

# A client (cam::Client): joins a namespace, asks agents and environments, leaves when destroyed.
cam_add_doctest(client cam_client_tests client.cpp)

# The facade of the adapters: reached by id, name and fragment, here and from another environment, at the turn
# boundary on the thread of the environment; it pushes and asks; no broadcast; idle alone; detached; a client's.
cam_add_doctest(adapter cam_adapter_tests adapter.cpp)

# Generator of the seeded System.Random of .NET, against the series of the C#.
cam_add_doctest(dotnet_random cam_dotnet_random_tests dotnet_random.cpp)
target_compile_definitions(cam_dotnet_random_tests PRIVATE CAM_VECTORS_DIR="${CMAKE_CURRENT_LIST_DIR}/vectors")

# Random order of the sequential modes: the turn orders of the C# with the .NET generator, portable Mt19937, seeds.
cam_add_doctest(random_order cam_random_order_tests random_order.cpp)
target_compile_definitions(cam_random_order_tests PRIVATE CAM_VECTORS_DIR="${CMAKE_CURRENT_LIST_DIR}/vectors")

# Text of a message as the C# reads it: Parse, Parse1P, Format with names.
cam_add_doctest(message_parse cam_message_parse_tests message_parse.cpp)

# Catalogue of the agent types of the process: automatic names, CAM_AGENT_TYPE, conflicts, migration.
cam_add_doctest(agent_types cam_agent_types_tests agent_types.cpp)

# The helpers the codecs, the transports and the environment share: the errors of an invalid envelope and of a failed
# transport, the clock of the envelopes and of the presence.
cam_add_doctest(shared_helpers cam_shared_helpers_tests shared_helpers.cpp)

# Identifiers: version 4 UUIDs, short agent identifiers, uniqueness from several threads.
cam_add_doctest(identifier cam_identifier_tests identifier.cpp)

# Worker of the network transports: the jobs posted before the start run in order, a stop drops the pending ones.
cam_add_doctest(worker cam_worker_tests worker.cpp)

# Alone: one measures a cost, the other starts 128 000 threads, and a machine busy with other tests fails them
set_tests_properties(unit.transport unit.parallel_turns PROPERTIES RUN_SERIAL ON)

# The launcher of the tests that pass on a regular expression (support/run_checked.cmake): the output of a command that
# succeeds goes through, an error exit code is reported.
add_test(NAME unit.run_checked_passes COMMAND ${CAM_RUN_CHECKED} ${CMAKE_COMMAND} -E echo "launcher ok")
set_tests_properties(unit.run_checked_passes PROPERTIES LABELS unit PASS_REGULAR_EXPRESSION "launcher ok"
	FAIL_REGULAR_EXPRESSION "cam: exit code" TIMEOUT 60)
add_test(NAME unit.run_checked_reports_exit_code COMMAND ${CAM_RUN_CHECKED} ${CMAKE_COMMAND} -E false)
set_tests_properties(unit.run_checked_reports_exit_code PROPERTIES LABELS unit PASS_REGULAR_EXPRESSION "cam: exit code 1" TIMEOUT 60)

# The tests that reach internal headers of the core (the loopback transport, the compact and json codecs, the test
# hooks)
foreach (l_target IN ITEMS cam_transport_tests cam_connect_tests cam_transport_registry_tests cam_network_config_tests
		cam_admin_tests cam_agent_types_tests cam_adapter_tests cam_meeting_point_tests)
	target_link_libraries(${l_target} cam_core_internal)
endforeach()

# Each test of this folder gets its own rendezvous folder of the machine bus (tests/CMakeLists.txt)
if (COMMAND cam_isolate_machine_bus)
	cam_isolate_machine_bus()
endif()
