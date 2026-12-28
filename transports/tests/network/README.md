# Network tests

The transports and the MQTT adapter, over a real network, always on this machine. Each program is skipped without what it
needs.

``` bash
CAM_MQTT_HOST=127.0.0.1 CAM_MQTT_PORT=1883 ctest --preset debug-network
ctest --preset debug -LE network      # everything else
```

| Test | File | What it needs |
|---|---|---|
| `network.zenoh` | `zenoh_tests.cpp` | a build with Zenoh; no router, no multicast |
| `network.zenoh.closures` | `zenoh_tests.cpp` | the same, under ThreadSanitizer |
| `network.zenoh_open` | `zenoh_open_tests.cpp`, `zenoh_failed_open_tests.cpp` | a build with Zenoh; the transport alone, without the facade |
| `network.zenoh_tls` | `zenoh_tls_tests.cpp` | the same, and `openssl` for its certificates |
| `network.mqtt` | `network_tests.cpp` | a build with MQTT, and a broker |
| `network.mqtt_adapter` | `mqtt_adapter_tests.cpp` | the same |
| `network.mqtt_silent` | `mqtt_silent_tests.cpp` | a build with MQTT; the test plays a broker that says nothing |
| `network.actressmas` | `actressmas_tests.cpp` | nothing: the test runs a server with the rules of the C# one |

## The broker

| Variable | What it gives |
|---|---|
| `CAM_MQTT_HOST`, `CAM_MQTT_PORT` | the broker; without them, its tests are skipped |
| `CAM_MQTT_BROKER_CONTROL` | a command that takes `stop` or `start`, for the reconnections |
| `CAM_MQTT_TLS_PORT` | its port over TLS |
| `CAM_MQTT_CA_FILE`, `CAM_MQTT_OTHER_CA_FILE` | the authority that signed it, and another one, which must be refused |

`tests/tools/mqtt-tls-certificates.sh <folder>` makes these certificates. Any Mosquitto 2 will do; two machines may share
it, for each run draws its own names.

## How they work

- **Two environments of one process** would meet in memory: each opens its own connection (`open_unshared`), so that they
  talk through the network. The last cases let them share it, as a program does.
- **Across two processes**, a program starts itself again as a peer ([`Peer.hpp`](../../../tests/support/Peer.hpp)): messages,
  a request, a move, and the death of the peer. The peer ends with the test: none outlives it.
