# CPPActressMAS: MQTT transport

Built when `CAM_TRANSPORT_MQTT=ON` (OFF by default), as the library `CPPActressMAS_mqtt`: link it and call
`cam::transport::mqtt::enable()` (or `cam::transports::enable_all()`) before the first connect. URL:
`mqtt://host:port/namespace`.

| File | Role |
|---|---|
| `MqttTransport.{h,cpp}` | MQTT 5 transport on the libmosquitto C client: one connection per transport (node), its own loop thread, `TCP_NODELAY`, presence retained on the broker, waits bounded in time. |
| `MosquittoLibrary.h` | libmosquitto initialised once per process, for the MQTT transport and the MQTT adapter alike |
| `MosquittoLoop.{h,cpp}` | The network thread of a libmosquitto client, for the MQTT transport and the MQTT adapter alike: reconnects as `mosquitto_loop_forever`, and ends in bounded time when the broker answers no more |
| `CMakeLists.txt` | Fetches libmosquitto 2.1.4 and cJSON 1.7.19 (`FetchContent`, pinned by SHA-256) and builds the static client library of libmosquitto with TLS, against OpenSSL 3 or 4, and cJSON as a static library (CMake 3.24 or later); builds the library `CPPActressMAS_mqtt` over the core; on macOS, takes the OpenSSL of Homebrew when no `OPENSSL_ROOT_DIR` is given. |

## Notes
- **Broker**: any MQTT 5 broker; the tests use a local Mosquitto with `set_tcp_nodelay true` (`network.mqtt`, skipped without `CAM_MQTT_HOST`).
- **Connection**: `open()` waits for the CONNACK of the broker (`m_connect_timeout`, 5 s by default, then `Timeout`);
  a broker that cuts the connection before it, as on a refused certificate, fails `open()` at once with
  `TransportFailure` and the last error that libmosquitto logged.
- **An address that never answers**: `open()` and `close()` keep to their delays too. The system may hold the connection
  for more than a minute, and nothing interrupts it: the network thread is left alone, runs no callback, and ends once
  the system gives up.
- **Closing**: `close(timeout)` waits for the broker to hold the departure of the node (`timeout` at most), then one
  second at most for it to close the connection: a broker that answers no more does not hold the caller.
- **SIGPIPE**: over TLS, OpenSSL answers the closing alert of the broker on a socket that libmosquitto shut for
  writing after the DISCONNECT; the transport makes SIGPIPE ignored for the process when its action is still the
  default, a handler of the application stays (zenoh-c ignores it for the whole process when it loads).
- **Dependencies**: libmosquitto (EPL-2.0 or EDL-1.0, that is BSD-3-Clause), cJSON (MIT), OpenSSL for TLS (Apache-2.0).
