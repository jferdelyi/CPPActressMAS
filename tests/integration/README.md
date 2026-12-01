# Integration tests

Several environments of one process, connected through the loopback transport, in memory: no network, no broker,
deterministic (one turn per `start()`). Label `integration`, tests `integration.<name>`.

| Test | File | What it checks |
|---|---|---|
| `integration.loopback` | `loopback.cpp` | Environments connected through the loopback transport, in memory and serializing with every codec: messages by id, name, fragment and broadcast across environments, scopes, the directory of the agents, unknown destinations, refused identifiers, duplicates and losses injected by the transport, three environments on one transport, `can_move` |
| `integration.migration` | `migration.cpp` | The migration of an agent between environments: round trip with its id, state and observables, refusals, lost or late acceptance, lost confirmation, messages that follow the agent, texts carried by the offer, Parallel mode, disconnection during a move, the observables an agent brings seen at its arrival, the setup in the same turn as the first action at the destination |
| `integration.transparent_loopback` | `transparent_loopback.cpp` | Environments of one process without configuration: started, they reach each other through the loopback of the process (unicast, network scope, migration, in every mode), hidden from `is_connected()` and `statistics()`; alone there, offline answers; a namespace of its own (`m_namespace`) isolates an environment; an explicit connection or transport replaces the implicit loopback; `disconnect()` leaves it for good; two environments running at the same time; `set_network` that takes an environment without configuration to another namespace at once; the `Loopback` protocol, which connects visibly; a request from outside answered by the agent of another environment, the late reply dropped and counted |

``` bash
ctest --preset debug-integration
```
| `integration.machine` | `machine.cpp` | The loopback across two processes of one machine: the program starts itself again as a peer (`--peer`, `support/Peer.hpp`), whose two environments are reached as one node, by id and by broadcast, each message once; an agent migrates there and back; the death of the peer (killed, not under Windows) takes its environments offline; without configuration two processes meet in `default`; two rendezvous folders never meet; a socket file left by a dead process is removed, a fresh one kept; a process that publishes to another one as it leaves goes on running (no SIGPIPE); a machine that cannot be joined (path too long) leaves the loopback to the process and says why (`machine_error()`). No service: the processes meet in the rendezvous folder of the test (`CAM_LOCAL_DIR`); a request from outside answered by an agent of the other process; a client reads an environment of the other process through the administration channel |
