# Network tests

The network transports, label `network` plus the transport (`mqtt`, `zenoh` or `actressmas`). Each program skips with
exit code 77 (reported as skipped by CTest) when its transport is not built or its server is missing (each program
registers the transports of the build, `cam::transports::enable_all()`); `-LE network` keeps a run off the network.

The helpers give each environment its network (`set_network`: protocol, host, port, namespace) and connect it through a
factory (`set_transport_factory`): a transport of its own (`transport::open_unshared`), so two environments of one process
talk through the protocol.
With Zenoh, the two environments of a test share the same meeting point: the first listens on it, the second connects to
it. The cases at the end connect without a factory: two environments of the process in the same namespace then talk
through the loopback of the process, the network copies of their traffic are dropped, and two namespaces stay isolated;
with the same meeting point, they share one transport (one Zenoh session, one MQTT client), which the cases on sharing
check through the facade (`transport::open`), the port the shared session keeps, and a broadcast received once by an
environment that arrives while another broadcasts.

**Across two processes.** Each program starts itself again as a peer (`--peer serve <port> <namespace>`,
`tests/support/Peer.hpp` of the core, through `PeerProcess`): two environments of the peer, `peer-a` and `peer-b`, on
the network of the test, which share one transport. The peer leaves the loopback of the machine (a rendezvous folder of
its own), so that it meets the test only through the network; with `serve-machine` (Zenoh), it shares the folder of the
test: two processes of the machine then reach each other through the loopback even when their Zenoh peers do not meet,
and a process reached by both paths joins once, leaves once and receives a message by id whichever path brings it. The
cases check that both are reached through one node, a round trip by id, a request from outside (`ask`) answered by the
echo of the peer, a client that reads an environment of the peer (administration channel, through Zenoh and through the
broker), an agent of the peer that answers an adapter of a client (Zenoh), a broadcast received once by each, an agent
that migrates there and back, and the death of the peer (killed, not on Windows) seen by the test: the end of its
liveliness with Zenoh, its testament with MQTT. The peer prints what it records, ends when the test leaves, or, when the
test is a client (which no environment sees leave), when it says bye (or after 40 s); a test waits for its end: no
process outlives a test.

| Test | File | Needs |
|---|---|---|
| `network.mqtt` | `network_tests.cpp` | The MQTT transport (`CAM_TRANSPORT_MQTT`) and a broker: `CAM_MQTT_HOST` and `CAM_MQTT_PORT`. The reconnection case also needs `CAM_MQTT_BROKER_CONTROL`, a command that takes `stop` or `start` and stops or starts the broker; without it, that case is skipped. The TLS cases need a listener of the same broker for MQTTS and the certificates of `tests/tools/mqtt-tls-certificates.sh`: `CAM_MQTT_TLS_PORT`, `CAM_MQTT_CA_FILE` (the authority that signed the broker) and `CAM_MQTT_OTHER_CA_FILE` (another one, refused); without them, those cases are skipped. They put SIGPIPE back to its default action, as in a program without Zenoh (zenoh-c ignores it when it loads). The case of a reset connection goes through a TCP relay of the test on 127.0.0.1, which resets the connection under the transport (POSIX only). Namespaces get a random suffix per process, so two machines can share a broker. |
| `network.mqtt_adapter` | `mqtt_adapter_tests.cpp` | The MQTT adapter (`CAM_ADAPTER_MQTT`) and a broker, as `network.mqtt`: the external bus is played by a client of libmosquitto; the bus pushes to an agent, asks one through MQTT 5 request and response, an agent acts on the bus; the administration service asked through a route with the payload alone; a question without a response topic, one left unanswered and an order that is not one are counted; a broker that does not answer is refused. Topics carry a random suffix per process |
| `network.mqtt_silent` | `mqtt_silent_tests.cpp` | The MQTT transport, and no broker: the test plays one on 127.0.0.1 that answers, says nothing or cuts the connection (POSIX sockets, not built on Windows). The openings of the transport and of the adapter, and the closing of the transport, keep to their delay; the delays between two reconnections |
| `network.zenoh` | `zenoh_tests.cpp` | The Zenoh transport (`CAM_TRANSPORT_ZENOH`). Peers of the process, or of a peer process, on 127.0.0.1, explicit endpoints (ports 17447 to 17486, in the range of these tests: `tests/README.md`), no multicast, no router. |
| `network.zenoh.closures` | `zenoh_tests.cpp` | Under ThreadSanitizer only: the case of `network.zenoh` where an environment leaves again and again while another one broadcasts, without the suppression that covers the closures given to zenoh-c. Fails on a report about the freeing of a closure |
| `network.actressmas` | `actressmas_tests.cpp` | The ActressMAS transport (`CAM_TRANSPORT_ACTRESSMAS`), and no service: containers of this process on 127.0.0.1, through the relay of the tests (`tests/support/ActressMasRelay.hpp` of the core), which follows the rules of the `ContainerServer` of the C#. The presence from the list of the server, a message by `name@container` or to every other container, the reply by id, a name already held, the loss of the server, what the protocol cannot carry, the frames that cannot be read, a close that keeps to its deadline |

``` bash
CAM_MQTT_HOST=127.0.0.1 CAM_MQTT_PORT=1883 ctest --preset debug-network
ctest --preset debug -LE network
```
