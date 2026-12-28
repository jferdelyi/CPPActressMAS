# The Zenoh transport

Links environments without a broker: one listens, the others connect to it. Option `CAM_TRANSPORT_ZENOH`, library
`CPPActressMAS_zenoh`, `cam::transport::zenoh::enable()`. How to use it: [docs/NETWORK.md](../../../docs/NETWORK.md).

| File | What it holds |
|---|---|
| `ZenohTransport.h` | the transport: one Zenoh session per program, as a peer or a client |

## Good to know

- **zenoh-c and zenoh-cpp 1.7.1 exactly** must be installed, from their release archives, in a folder that
  `CMAKE_PREFIX_PATH` names. zenoh-c is linked statically under macOS, as a shared library elsewhere.
- **SIGPIPE is ignored for the whole process**: zenoh-c does so when it loads.
- **With the three certificate files, everything is encrypted** and only the holders of a certificate join
  ([docs/CERTIFICATES.md](../../../docs/CERTIFICATES.md)). Without them, everything travels in clear.
