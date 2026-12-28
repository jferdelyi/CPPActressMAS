# Unit tests

The pieces of the library alone, one program per piece. The top of each file says what it checks.

``` bash
ctest --preset debug-unit
```

**The agents and their environment**

| Test | What it checks |
|---|---|
| `unit.smoke` | the public API, in one environment |
| `unit.turns`, `unit.random_order`, `unit.parallel_order` | the turns, and the order of the agents |
| `unit.parallel_turns` | in parallel, every agent runs once per turn, short turns and changes between two turns included, and a slow one holds back no other |
| `unit.agent_search` | the shortcuts of the searches give what a plain search gives |
| `unit.delivery`, `unit.message_parse` | a message reaches who it should, in order, and reads as in the C# |
| `unit.observables` | what an agent sees of the others |
| `unit.removal`, `unit.idle`, `unit.pause` | agents that leave, an environment without agents, a pause |
| `unit.agent_types` | the types that may arrive from another program |

**From outside**

| Test | What it checks |
|---|---|
| `unit.look` | what the agents show: when it is seen, by an id, from outside, and once an agent leaves |
| `unit.watch` | what an agent is told of the others: when, of whom, until when, and at random against what it sees |
| `unit.grid`, `unit.grid_parallel` | the agents of a grid: one per cell, seen where they are, the cells they leave; the same with many threads |
| `unit.space`, `unit.space_parallel` | every space, a grid, a plane or hexagons: the same tests against a list of all the agents; the same order with any number of threads |
| `unit.share` | a value the agents share: when a change of it is read, and that none is lost |
| `unit.ask_agents` | what an agent waits for: the replies of others, or a number of turns |
| `unit.background`, `unit.random` | a simulation in the background; its draws |
| `unit.meeting` | environments that find each other, and a move that did not take place |
| `unit.ask` | a request to an environment that an agent answers: its reply, its deadline or its end |
| `unit.requests` | what an environment answers to the outside, and what it refuses |
| `unit.client` | a program that joins without running agents |
| `unit.admin` | the administration channel: what it reads, what it refuses |
| `unit.adapter` | an adapter, with a bus made of memory |

**The network, without a network**

| Test | What it checks |
|---|---|
| `unit.connect`, `unit.network_config`, `unit.meeting_point` | the settings, the URLs they make, and which connections are shared |
| `unit.transport_registry` | a protocol that nobody registered is refused |
| `unit.transport` | the codecs, and the inbox of an environment (`envelope_codec.cpp`, `endpoint.cpp`, `actressmas_codec.cpp`) |
| `unit.worker` | the thread that runs jobs in order |

**The machinery**

| Test | What it checks |
|---|---|
| `unit.content` | what a send takes, from an agent and from outside |
| `unit.mpsc_queue`, `unit.recycling_allocator`, `unit.message_pointer` | the mailbox and the memory, with several threads |
| `unit.agent_id`, `unit.identifier`, `unit.shared_helpers` | identifiers, errors, clock |
| `unit.dotnet_random` | the random numbers of .NET |
| `unit.run_checked_passes`, `unit.run_checked_reports_exit_code` | the launcher `support/run_checked.cmake` |

## The vectors

`vectors/` holds the expected bytes and series.

| Folder | What it holds |
|---|---|
| `envelope/<codec>/v1/` | envelopes, as bytes (`.bin`) and as text (`.json`); a new format is a new folder, `v1` never changes |
| `rng/` | random numbers and turns of the C#, made by [`csharp-ref`](../../Examples/tests/tools/csharp-ref/README.md) |
