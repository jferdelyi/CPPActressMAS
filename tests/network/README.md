# Network tests

The network transports, label `network` plus the transport (`mqtt` or `zenoh`). Each program skips with exit code 77
(reported as skipped by CTest) when its transport is not compiled in or its server is missing; `-LE network` keeps a
run off the network.

The helpers give each environment its network (`set_network`: protocol, host, port, namespace) and connect it through a
factory (`set_transport_factory`): a transport of its own (`transport::open_unshared`), so two environments of one process
talk through the protocol.
With Zenoh, the two environments of a test share the same meeting point: the first listens on it, the second connects to
it. The cases at the end connect without a factory: two environments of the process in the same namespace then talk
through the loopback of the process, the network copies of their traffic are dropped, and two namespaces stay isolated;
with the same meeting point, they share one transport (one Zenoh session, one MQTT client), which the cases on sharing
check through the facade (`transport::open`), the port the shared session keeps, and a broadcast received once by an
environment that arrives while another broadcasts.

**Across two processes.** Each program starts itself again as a peer (`--peer serve <port> <namespace>`, `Peer.hpp`,
through `PeerProcess` of `tests/support/`): two environments of the peer, `peer-a` and `peer-b`, on the network of the
test, which share one transport. The cases check that both are reached through one node, a round trip by id, a
broadcast received once by each, an agent that migrates there and back, and the death of the peer (killed, not on
Windows) seen by the test: the end of its liveliness with Zenoh, its testament with MQTT. The peer prints what it
records, ends when the test leaves (or after 40 s), and a test waits for its end: no process outlives a test.

| Test | File | Needs |
|---|---|---|
| `network.mqtt` | `network_tests.cpp` | The MQTT transport (`CAM_TRANSPORT_MQTT`) and a broker: `CAM_MQTT_HOST` and `CAM_MQTT_PORT`. The reconnection case also needs `CAM_MQTT_BROKER_CONTROL`, a command that takes `stop` or `start` and stops or starts the broker; without it, that case is skipped. Namespaces get a random suffix per process, so two machines can share a broker. |
| `network.zenoh` | `zenoh_tests.cpp` | The Zenoh transport (`CAM_TRANSPORT_ZENOH`). Peers of the process, or of a peer process, on 127.0.0.1, explicit endpoints (ports 17447 to 17473, and 17475), no multicast, no router. |

``` bash
CAM_MQTT_HOST=127.0.0.1 CAM_MQTT_PORT=1883 ctest --preset debug-network
ctest --preset debug -LE network
```
