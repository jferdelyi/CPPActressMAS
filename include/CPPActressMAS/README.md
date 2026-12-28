# The core: public headers

What a program includes: `#include <CPPActressMAS/Environment.h>` brings the environments, the agents and the messages.
Every function on one page: [API.md](../../API.md).

| File | What it holds |
|---|---|
| `Environment.h` | runs the agents turn by turn, delivers their messages, joins a network |
| `EnvironmentConfig.h` | its settings: how many turns, in which order, which rights |
| `NetworkConfig.h` | its network: the protocol, the meeting point, the namespace, the credentials |
| `Network.h` | how far a send goes, what is known of the other environments, the counters |
| `Result.h` | the value of an operation, or its error |
| `Agent.h` | the base class of your agents |
| `Look.h` | what an agent sees of the others |
| `Grid.h`, `Plane.h` | cells, or points, where agents stand, for those that need a place; to include when used |
| `Space.h` | what every space does: to make one of yours ([docs/SPACES.md](../../docs/SPACES.md)) |
| `Map.h` | the geometry of a space: all that a new one has to write |
| `AgentId.h` | the identifier of an agent |
| `Random.h` | the draws of the agents, the same for the same seed |
| `Run.h` | a simulation that runs in the background |
| `Print.h` | prints whole lines from several threads |
| `AgentTypes.h` | the types of agents that may arrive from another program |
| `Message.h` | a message, and its content: a text, a JSON value or bytes |
| `Client.h` | asks the environments without running any agent |
| `Adapter.h` | joins an environment to an external bus |
| `AdminRights.h` | who may read a running system, and who may act on it |
| `AggregateException.h` | the exceptions of the agents of a parallel turn, thrown together |

| Folder | What it holds |
|---|---|
| [`transport/`](transport/README.md) | how environments talk to each other |
| [`detail/`](detail/README.md) | the machinery; a program does not include it |
| [`util/`](util/README.md) | identifiers, clock, base64, the random numbers of .NET |

The sources are at the same paths in [`src/CPPActressMAS/`](../../src/CPPActressMAS/README.md). The MQTT and Zenoh transports
and the adapters are libraries of their own, in [`transports/`](../../transports/README.md).

## Good to know

- **A message may be handled in the turn that sent it**, when its receiver has not run yet, as in ActressMAS.
- **`Parallel` runs the agents of a turn on several threads**; the other modes use the calling thread only.
- **No network is opened** until the settings name a protocol: [docs/NETWORK.md](../../docs/NETWORK.md).
- **An `AgentId` holds 15 characters at most**, in 16 bytes: it is copied and compared as two machine words.
