# Unit tests

The pieces of the library alone, one doctest program per piece (label `unit`, tests `unit.<name>`). Agents never
assert: the checks of doctest are not made for the threads of a Parallel turn, and an exception thrown by an agent stops
the simulation, so they record what happens (`support/Recorder.hpp`) and the test checks after `start()`.

| Test | File | What it checks |
|---|---|---|
| `unit.smoke` | `smoke.cpp` | The public API in one environment: configuration and modes, delivery by id, name, fragment and broadcast, typed contents, shared texts, lookups (from the environment and from an agent), global data (whole or by key), messages built by hand, stopping and removal, empty environments, Parallel turns; the internals that stay out of the API (checked when compiling) |
| `unit.transport` | `envelope_codec.cpp`, `endpoint.cpp`, `actressmas_codec.cpp` | The transport layer without an environment: envelope codecs (round trips, binary vectors, malformed input), `Endpoint` (sequences, deduplication, reordering, overflows, counters, the kind each member announced), the kind of a presence (version 1.2) and the hold of an acceptance and the proof of a move (version 1.3) and the positions of a confirmation (version 1.4) in each codec, the ActressMAS wire codec against bytes captured from the C# code |
| `unit.connect` | `connect.cpp` | `Environment::connect()`: the network kept by the environment, the transports compiled in, a custom factory, the shared loopback of a namespace and its codec, and the URLs the facade refuses (unknown scheme, malformed, unknown codec) |
| `unit.transport_registry` | `transport_registry.cpp` | The registry of the schemes, without any transport library: only the loopback listed, the URLs of MQTT, Zenoh and ActressMAS refused with the call that brings them, a registered scheme that opens its transport and connects an environment, a scheme registered again replaced, registrations from several threads at once |
| `unit.meeting_point` | `meeting_point.cpp` | The transport a URL shares in the process: two Zenoh URLs with the same endpoints share one, whatever the order and the empty values of their lists (the scheme zenoh registered on the loopback, alone in its program) |
| `unit.network_config` | `network_config.cpp` | `NetworkConfig`: its defaults, the URL and the transport configuration each protocol builds (ports by default, namespace, codec, MQTT version, credentials, TLS, ActressMAS container), Zenoh that connects when it cannot listen, the refusals (nothing to connect to, no container, invalid namespace, another namespace, `set_network` while connected), the names of the protocols (`protocol_of`) |
| `unit.mpsc_queue` | `mpsc_queue.cpp` | The queue of the agent messages: arrival order, several producers at once, nodes recycled per thread |
| `unit.recycling_allocator` | `recycling_allocator.cpp` | Blocks recycled per thread: reuse, release from another thread, threads that end, arrays |
| `unit.message_pointer` | `message_pointer.cpp` | The pointer to a message with its counter inside: copies, assignments, moves, kept messages, release across threads |
| `unit.agent_id` | `agent_id.cpp` | The identifier of an agent: size, capacity, literals, comparisons, hash, stream, JSON |
| `unit.shared_helpers` | `shared_helpers.cpp` | The helpers the codecs, the transports and the environment share: the errors of an invalid envelope and of a failed transport, the clock |
| `unit.identifier` | `identifier.cpp` | UUIDs and short agent identifiers, unique from several threads |
| `unit.worker` | `worker.cpp` | The worker of the network transports: the jobs posted before its start run in order, a stop drops the pending ones |
| `unit.removal` | `removal.cpp` | Removal of agents: deferred to the turn boundary during a turn, at once outside a turn |
| `unit.observables` | `observables.cpp` | What an agent sees of the others before each action, as the C#: its filter, never itself, nor empty observables, nor a stopped agent; the default filter; in a sequential turn the writes of the agents that ran before; in Parallel a copy never half written; an agent added during the turn; a copy published again only when it changes |
| `unit.turns` | `turns.cpp` | The turn loop: the exceptions of the agents (raw in the Sequential modes, together at the end of a Parallel turn in an `AggregateException`, without `turn_finished` nor `simulation_finished`); the setup alone at the first turn of an agent, or in the same turn as its first see and action |
| `unit.delivery` | `delivery.cpp` | Delivery and turn semantics: the order of the messages of a sender, agents and messages from another thread while the environment runs, a shared read-only JSON content, the first agent of a name or a fragment (the one a search finds first), a broadcast with or without its sender, `send_to_many`, `all_agents` |
| `unit.ask` | `ask.cpp` | A request from outside the agents (`Environment::ask`, `ask_by_name`): the agent answers its sender and the reply resolves the future, in every mode; `UnknownDestination` at once, `Timeout` at the deadline, `Cancelled` when the environment ends; a late reply dropped; 8 threads × 100 requests at once, each with its own reply |
| `unit.idle` | `idle.cpp` | An environment with no agent: it ends by default, as the C#; with `m_stop_if_empty` off, it runs no turn, spends almost no processor, runs an agent added from another thread, sends a request and receives its reply (even when it joined after the agent was announced: what waits behind a missing sequence is given out at rest), receives an agent by migration, then idles again; `stop()` ends it, idle or running |
| `unit.pause` | `pause.cpp` | A pause (`Environment::pause`, `resume`, `step`): asked from any thread or before `start()`, it holds the simulation at its next turn boundary; `step(n)` runs n turns then holds again, on a paused or a running simulation; `resume()` drops the turns still asked; `stop()` ends a paused simulation; an empty one ends or waits as without a pause |
| `unit.admin` | `admin.cpp` | The administration channel (`cam-admin`, read only): what an environment is, its agents, one agent with its observables and saved state (a `save_state()` that throws included); the errors; the channel turned off; the answer in the content encoding of the request (JSON text, MessagePack, CBOR, text), checked on the envelopes; reading changes nothing of the agents; an agent named `cam-admin` refused when it arrives by migration |
| `unit.client` | `client.cpp` | A client (`cam::Client`): joins a namespace, with or without a protocol, asks agents and environments, its presence (that of a client) goes offline when destroyed; its waiting requests end with `Cancelled`; no list of environments shows it and no hook of an environment is called for it, yet an agent and another client reach its adapters; asked as an environment, or asked by name for `cam-admin`, it answers at once `UnknownDestination`; an `add` or an agent on the move sent to it through the transport gets no answer; an agent asked to move to it stays where it is |
| `unit.adapter` | `adapter.cpp` | The facade of the adapters (`cam::Adapter`), with an adapter in memory (`support/MemoryAdapter.hpp`): reached by id, name, fragment and among all, at the turn boundary on the thread of the environment; it pushes, asks and receives the reply to what it sent; no broadcast, not counted as an agent; an environment with an adapter alone stays idle and serves it; reached from another environment of the process, announced when attached during the simulation; detached, a name taken, an adapter that cannot open; closed at the end of its environment; attached to a client; the administration service asked by its name from an adapter (JSON and text), off, answering its own environment only and never a fragment; the name `cam-admin` refused to an agent and to an adapter; an ask by name with the local scope reaching an adapter; an environment without a network path serving its adapters and its service |
| `unit.dotnet_random` | `dotnet_random.cpp` | The generator of the seeded `System.Random` of .NET, against the series of the C# |
| `unit.random_order` | `random_order.cpp` | The random order of the sequential modes: the turn orders of the C#, portable Mt19937, seeds |
| `unit.dotnet_concurrent_order` | `dotnet_concurrent_order.cpp` | The order of a `ConcurrentDictionary` of .NET: the string hash and the order of every scenario of the C# at four processor counts, the fall back to the randomized hash, the names the C# refuses (duplicates, invalid UTF-8) |
| `unit.parallel_order` | `parallel_order.cpp` | The order of the agents of a Parallel environment, the one of the C#: `all_agents`, the filtered agents, `random_agent`, the perception and the start of a turn; the Sequential modes keep the order of addition |
| `unit.message_parse` | `message_parse.cpp` | The text of a message as the C# reads it: `Parse`, `Parse1P`, `Format` with names |
| `unit.agent_types` | `agent_types.cpp` | The catalogue of the agent types of the process: automatic names, `CAM_AGENT_TYPE`, conflicts, migration |
| `unit.run_checked_passes`, `unit.run_checked_reports_exit_code` | `CMakeLists.txt` | The launcher of the tests that pass on a regular expression (`support/run_checked.cmake`): the output of a command that succeeds goes through, an error exit code is reported |

**Data** (`vectors/`):
- `envelope/<codec>/v1/`: the binary vectors of each envelope codec (`.bin`, with the envelope in `.json`).
  `CAM_WRITE_VECTORS=1` in the environment writes them again; a change of format is a new version folder, never a
  rewrite of `v1`.
- `rng/`: the series of the seeded `System.Random` of .NET and the turn orders of the C#, produced by
  `Examples/tests/tools/csharp-ref` (`rng`, `trace`).
- `order/`: the order of the agents of a parallel `EnvironmentMas` (its `ConcurrentDictionary`) and the string hash of
  .NET, at `DOTNET_PROCESSOR_COUNT` 1, 4, 8 and 16, produced by `Examples/tests/tools/csharp-ref` (`order`).

``` bash
ctest --preset debug-unit
tests/run.sh asan unit
```
