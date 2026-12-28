# Transports and adapters

What links CPPActressMAS to the rest of the world. Each one is a library of its own over the core, off by default.

- A **transport** links environments through a network: [docs/NETWORK.md](../docs/NETWORK.md).
- An **adapter** joins an environment to an external bus: [docs/ADAPTERS.md](../docs/ADAPTERS.md).

| Folder | What it links to | Option | Library |
|---|---|---|---|
| [`transport/zenoh/`](transport/zenoh/README.md) | other environments, without a broker | `CAM_TRANSPORT_ZENOH` | `CPPActressMAS_zenoh` |
| [`transport/mqtt/`](transport/mqtt/README.md) | other environments, through an MQTT broker | `CAM_TRANSPORT_MQTT` | `CPPActressMAS_mqtt` |
| [`transport/actressmas/`](transport/actressmas/README.md) | the server of ActressMAS (C#) | `CAM_TRANSPORT_ACTRESSMAS` | `CPPActressMAS_actressmas` |
| [`adapter/mqtt/`](adapter/mqtt/README.md) | the devices of an MQTT bus | `CAM_ADAPTER_MQTT` | `CPPActressMAS_mqtt_adapter` |
| [`adapter/rest/`](adapter/rest/README.md) | the programs that speak HTTP | `CAM_ADAPTER_REST` | `CPPActressMAS_rest_adapter` |

## Use a transport

Turn its option on, link `CPPActressMAS_transports`, and register once the transports of the build:

``` cpp
#include <transport/all/Transports.h>

cam::transports::enable_all();
```

To take one only, link its library and call its own `enable()`. A protocol that nobody registered is refused
(`NotSupported`). An adapter needs no registration: link its library and attach it.

## Tests

| Test | What it checks |
|---|---|
| `unit.actressmas_transport`, `unit.transports` | the transports without a connection |
| `integration.rest_adapter`, `integration.rest_tls` | the REST adapter, on this machine; its HTTPS |
| [`network.*`](tests/network/README.md) | the transports and the MQTT adapter; skipped without what they need |

## For who changes this folder

It sees the core as an outside project would: through its targets, never by a path (`structure.boundaries` checks it).
`transport/ThreadSanitizer.h` is internal: it tells ThreadSanitizer about the order between threads that it cannot see.
