# CPPActressMAS: MQTT transport

Built when `CAM_TRANSPORT_MQTT=ON` (OFF by default), as the library `CPPActressMAS_mqtt`: link it and call
`cam::transport::mqtt::enable()` (or `cam::transports::enable_all()`) before the first connect. URL:
`mqtt://host:port/namespace`.

| File | Role |
|---|---|
| `MqttTransport.{h,cpp}` | MQTT 5 transport on the libmosquitto C client: one connection per transport (node), its own loop thread, `TCP_NODELAY`, presence retained on the broker, waits bounded in time. |
| `MosquittoLibrary.h` | libmosquitto initialised once per process, for the MQTT transport and the MQTT adapter alike |
| `CMakeLists.txt` | Fetches libmosquitto 2.0.22 (`FetchContent`, pinned by SHA-256) and builds its static client library with TLS; builds the library `CPPActressMAS_mqtt` over the core; on macOS, takes OpenSSL 3 of Homebrew when no `OPENSSL_ROOT_DIR` is given (libmosquitto 2.0.22 does not build against OpenSSL 4). |

## Notes
- **Broker**: any MQTT 5 broker; the tests use a local Mosquitto with `set_tcp_nodelay true` (`network.mqtt`, skipped without `CAM_MQTT_HOST`).
- **Dependencies**: libmosquitto (EPL-2.0 / EDL-1.0), OpenSSL for TLS.
