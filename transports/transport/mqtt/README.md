# The MQTT transport

Links environments through an MQTT broker. Option `CAM_TRANSPORT_MQTT`, library `CPPActressMAS_mqtt`,
`cam::transport::mqtt::enable()`. How to use it: [docs/NETWORK.md](../../../docs/NETWORK.md).

| File | What it holds |
|---|---|
| `MqttTransport.h` | the transport, over the C client libmosquitto: one connection per program, MQTT 5 or 3.1.1 |
| `MosquittoLoop.h` | the network thread of a client: it connects again after a loss, and ends in bounded time |
| `MosquittoTls.h` | the certificates and the checks of a connection over TLS |
| `MosquittoLibrary.h` | starts libmosquitto once for the whole program |

The last two serve the [MQTT adapter](../../adapter/mqtt/README.md) too.

## Good to know

- **Any broker will do.** For the shortest delays, give Mosquitto `set_tcp_nodelay true`.
- **`open()` waits for the broker** 5 seconds at most (`m_connect_timeout`), then gives `Timeout`. A refused certificate
  fails at once, with the last error of libmosquitto.
- **An address that never answers** holds no one: the network thread is left alone, and ends when the system gives up.
- **`close(timeout)`** waits for the broker to know that the environment left, then one more second at most.
- **SIGPIPE is ignored for the whole process**, unless your program already handles it: over TLS, OpenSSL may write to a
  closed socket.
- **CMake fetches and builds** libmosquitto and cJSON. OpenSSL, 3 or 4, comes from the system; under macOS, from Homebrew
  unless `OPENSSL_ROOT_DIR` says otherwise.
