# The machinery of the core

A program does not include these headers. They are public only because `Environment`, `Agent` and `Message` hold their
objects by value.

| File | What it holds |
|---|---|
| `AgentCollection.h` | the agents of an environment, and how a turn runs them |
| `TurnPool.h` | the threads of the `Parallel` mode |
| `DotnetConcurrentOrder.h` | the order in which the C# goes through the agents of a parallel environment |
| `MPSCQueue.hpp` | the mailbox of an agent: many threads write, one reads, without a lock |
| `RecyclingAllocator.hpp` | memory blocks used again, so that a message allocates nothing once warm |
| `Member.h` | what an environment and a client share: their id, connections, requests, adapters and presence |
| `AgentHost.h` | what an agent may ask of its environment |
| `EnvironmentRelays.h` | the two relays through which its agents and its member of the space call an environment |
| `EnvironmentRecords.h` | what an environment remembers of the moves in progress and of the administration requests |

An agent depends on `AgentHost`, never on `Environment`: there is no cycle between them.

Two more headers are internal, in `src/CPPActressMAS/detail/`: `Admin.h` answers the administration channel, `TestHooks.h` lets a
test act in the middle of the work of the core.
