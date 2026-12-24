# CPPActressMAS: transports and adapters

The optional modules of CPPActressMAS, each one a library of its own over the core, behind its CMake option, with its
own dependencies. A program links the library and registers it once before its first connect: each transport has its
`enable()`, and `cam::transports::enable_all()` (library `CPPActressMAS_transports`) registers every transport of the
build. A URL of a scheme nobody registered is refused (`NotSupported`).

This folder is meant to become a repository of its own: its CMake files see the core only through its targets
(`CPPActressMAS::CPPActressMAS`, `CPPActressMAS::test_support`) and the helpers of the tests (`tests/support/CamTests.cmake` of the
core). Its headers keep their include paths, `<transport/...>` and `<adapter/...>`. In its files, a path is written
from `transports/` (`tests/network/`), and a path of the core says so (`tests/support/` of the core).

| Folder | Role |
|---|---|
| [`transport/mqtt/`](transport/mqtt/README.md) | MQTT, library `CPPActressMAS_mqtt` (`CAM_TRANSPORT_MQTT`, libmosquitto built by the project, OpenSSL), `cam::transport::mqtt::enable()` |
| [`transport/zenoh/`](transport/zenoh/README.md) | Zenoh, library `CPPActressMAS_zenoh` (`CAM_TRANSPORT_ZENOH`, zenoh-c and zenoh-cpp 1.7.1 of the system), `cam::transport::zenoh::enable()` |
| [`transport/actressmas/`](transport/actressmas/README.md) | A client of the `ContainerServer` of ActressMAS v3.1 (C#), library `CPPActressMAS_actressmas` (`CAM_TRANSPORT_ACTRESSMAS`), `cam::transport::actressmas::enable()` |
| [`transport/all/`](transport/all/Transports.h) | `CPPActressMAS_transports`, always built: `cam::transports::enable_all()` |
| `transport/ThreadSanitizer.h` | Internal to the transports: tells ThreadSanitizer the orders between threads that it cannot see |
| `adapter/mqtt/` | The MQTT adapter, library `CPPActressMAS_mqtt_adapter` (`CAM_ADAPTER_MQTT`, with the MQTT transport): [`docs/ADAPTERS.md`](../docs/ADAPTERS.md) |
| `adapter/rest/` | The REST adapter, library `CPPActressMAS_rest_adapter` (`CAM_ADAPTER_REST`, cpp-httplib fetched by the project): [`docs/ADAPTERS.md`](../docs/ADAPTERS.md) |
| `tests/` | Their tests, with the labels of the tests of the core |

## Tests

| Test | File | What it checks |
|---|---|---|
| `unit.actressmas_transport` | `tests/unit/actressmas_transport.cpp` | The ActressMAS transport without a connection: `enable()` registers its scheme once, identifiers derived from the names, `name@container`, the content as the C# reads it |
| `unit.transports` | `tests/unit/transports.cpp` | `enable_all()`: each scheme of the build registered once, whatever the number of calls |
| `integration.rest_adapter` | `tests/integration/rest_adapter.cpp` | The REST adapter (`CAM_ADAPTER_REST`) on 127.0.0.1, a client of cpp-httplib playing the bus (label `rest`): the bus pushes to an agent (JSON and text), asks it by POST and by GET, reads the value the agent set; the administration service asked through a route with the payload alone; no reply in time (504), no agent of the name (404), a body too large (413), a path without route (404), a path compared as it is written; a question to an idle environment ending at its deadline; a port taken refused, a detached adapter no longer listening, a question in progress ending at once when the adapter is detached |
| `network.*` | [`tests/network/`](tests/network/README.md) | The network transports and the MQTT adapter; skipped without them or without their broker |
