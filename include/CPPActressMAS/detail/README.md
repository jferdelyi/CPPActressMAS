# The machinery of the core

A program does not include these headers. They are public only because `Environment`, `Agent` and `Message` hold their
objects by value.

| File | What it holds |
|---|---|
| `AgentCollection.h` | the agents of an environment, and how a turn runs them |
| `TurnPool.h` | the threads of the `Parallel` mode |
| `MPSCQueue.hpp` | the mailbox of an agent: many threads write, one reads, without a lock |
| `RecyclingAllocator.hpp` | memory blocks used again, so that a message allocates nothing once warm |
| `Member.h` | what an environment and a client share: their id, connections, requests, adapters and presence; what it asks of its host, and the host without agents |
| `Certificates.h` | the three files of a certificate, all given or none |
| `Correspondents.h` | the agents that wrote to an adapter: it may write back to them, and to no other |
| `AgentHost.h` | what an agent may ask of its environment |
| `Commons.h` | what the agents of an environment have in common: the turn, the spaces they share, the questions that wait for replies |
| `Shown.h` | what the agents show, and when the others see it |
| `Journal.h`, `Watch.h` | what changed in it, kept while an agent watches, and how that agent is told |
| `Walk.h`, `Window.h` | how a look goes through the boxes of a space, and those of a plane across its edges |
| `KeptApart.h` | the mark of a function kept out of its callers |
| `SharedValue.h` | a value that the agents share, and when a change of it is read |
| `EnvironmentRelays.h` | the two relays through which its agents and its member of the namespace call an environment |
| `PresenceTable.h` | the last presence of each environment, for a transport whose agents come and go |
| `EnvironmentRecords.h` | what an environment remembers of the moves in progress and of the administration requests |

An agent depends on `AgentHost`, never on `Environment`: there is no cycle between them.

More headers are internal, in [`src/CPPActressMAS/`](../../../src/CPPActressMAS/README.md).
