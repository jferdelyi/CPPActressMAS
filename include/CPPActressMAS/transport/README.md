# The transport layer

How environments talk to each other. An environment owns an `Endpoint`, attached to a `Transport`.

You want to link programs? Read [docs/NETWORK.md](../../../docs/NETWORK.md) first; this folder is for who writes a transport
([how](../../../docs/NETWORK.md#adding-a-transport)).

| File | What it holds |
|---|---|
| `Transport.h` | the interface a transport implements, and the registry that serves the environments of the process |
| `Endpoint.h` | the side of an environment: what leaves, what arrives, in order and once |
| `Envelope.h` | what travels |
| `Types.h` | addresses, options, settings, counters, `Error` and `Result` |
| `Facade.h` | opens a transport from a URL, and registers a new scheme |

| Folder | What it holds |
|---|---|
| [`codec/`](codec/README.md) | how an envelope becomes bytes |
| [`network/`](network/README.md) | what the network transports share |
| `actressmas/` | the wire format of the ActressMAS server (C#) |

The loopback, which links the programs of one machine, is internal:
[`src/CPPActressMAS/transport/loopback/`](../../../src/CPPActressMAS/transport/loopback/README.md). The transports over a network
are in [`transports/`](../../../transports/README.md).

- **A content is encoded only when it leaves the process.** Until then, the message keeps it as it is.
- **What a network thread brings waits** for the environment, which reads it between two turns.
