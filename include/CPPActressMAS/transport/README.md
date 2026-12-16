# CPPActressMAS: transport layer

How environments talk to each other: an environment connected to its network owns an `Endpoint` attached to a `Transport`.
The layer is part of the core library. A transport joins it by registering its scheme (`Facade.h`, `register_scheme`):
each network transport is a library of its own over the core, behind its CMake option, with its own dependencies, in
[`transports/`](../../../transports/README.md), and `cam::transports::enable_all()` (`transport/all/Transports.h`, library
`CPPActressMAS_transports`) registers those of the build in one call.

| File | Role |
|---|---|
| `Transport.h` | The `Transport` interface (`open`, `close`, `attach`, `detach`, `publish`, `capabilities`, `codec`) and the `EndpointRegistry` shared by every transport, which delivers in memory what stays in the process. |
| `Endpoint.{h,cpp}` | One member of the space (an environment or a client) on a transport: outbox flushed at the turn boundary, inbox, deduplication and reordering by sequence, directory of the agents of the other members, their presences and kinds, counters. |
| `Envelope.h` | What travels: the `Envelope` and its payloads (`AgentTransfer`, `AgentControl`, `Presence`, `DirectoryEvent`). |
| `Types.h` | Addresses and keys, send options, capabilities, configurations, statistics, events, `Error` and `Result`. |
| `Facade.{h,cpp}` | `open(url)`, `open_unshared(url)`, `parse_url`, `schemes`, `register_scheme`: the registry of the schemes (`loopback` always, the others once their library registers them), a URL of a scheme nobody registered refused (`NotSupported`), from the URL an environment builds from its network or a transport opened by hand; `open` shares its transports in the process (loopback per namespace, Zenoh and MQTT per meeting point and namespace; ActressMAS never), `open_unshared` never shares (tests, benchmarks, two nodes in one process). |

| Folder | Role |
|---|---|
| [`codec/`](codec/README.md) | Envelope codecs (`compact`, `protobuf` by default, `json`), the envelope schema, and the encoding of a message content at the network boundary. |
| [`loopback/`](../../../src/CPPActressMAS/transport/loopback/README.md), internal | Transport between the environments of one machine, reached by the scheme `loopback`: in memory within a process, through local sockets between processes; always compiled in. |
| [`network/`](network/README.md) | Parts shared by the network transports: presence cache, ordered worker thread. |
| [`transports/transport/all/`](../../../transports/transport/all/Transports.h) | `CPPActressMAS_transports`: `cam::transports::enable_all()` registers the network transports of the build. |
| [`transports/transport/mqtt/`](../../../transports/transport/mqtt/README.md) | MQTT transport, library `CPPActressMAS_mqtt` (`CAM_TRANSPORT_MQTT`, libmosquitto), registered by `cam::transport::mqtt::enable()`. |
| [`transports/transport/zenoh/`](../../../transports/transport/zenoh/README.md) | Zenoh transport, library `CPPActressMAS_zenoh` (`CAM_TRANSPORT_ZENOH`, zenoh-c and zenoh-cpp), registered by `cam::transport::zenoh::enable()`. |
| `actressmas/` | `ActressMasCodec`: the wire format of the ActressMAS v3.1 `ContainerServer` (C#), in the core whatever the option; the transport that is its client is in [`transports/transport/actressmas/`](../../../transports/transport/actressmas/README.md): a library of its own, `CPPActressMAS_actressmas` (`CAM_TRANSPORT_ACTRESSMAS`), registered by `cam::transport::actressmas::enable()`. |

## Notes
- **Content**: a message keeps its typed content locally; it is encoded only when it leaves the process.
- **Threads**: transports call the registry from their network threads; the environment drains its endpoint at the turn boundary, never during a turn.
- **Adding a transport**: see "Adding a transport" in the main [README](../../../README.md).
