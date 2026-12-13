# CPPActressMAS: ActressMAS transport

Talking to the ActressMAS v3.1 `ContainerServer` (C#), which is kept as it is: C++ environments are containers of a C#
simulation, `actressmas://host:port/<container>`.

The transport is a library of its own: link `CPPActressMAS_actressmas` and call `cam::transport::actressmas::enable()`
(or `cam::transports::enable_all()`, library `CPPActressMAS_transports`)
once before the first connect, or `actressmas://` is refused (`NotSupported`). It links the core the tests and the
examples link (`CAM_CORE_TARGET`): a program that links the other flavour of the core (shared or static) would have two
registries.

| File | Role |
|---|---|
| `ActressMasCodec.{h,cpp}`, in the core (`CPPActressMAS/transport/actressmas/`) | Wire format of the `ContainerServer`: 38-byte frame, BinaryFormatter (MS-NRBF) subset, base64 (`util/Base64`), UTF-16LE. Part of the core whatever the option. |
| `ActressMasTransport.{h,cpp}` | The client, in the library `CPPActressMAS_actressmas` (`CAM_TRANSPORT_ACTRESSMAS`), registered by `cam::transport::actressmas::enable()`: one TCP connection per container, the list of the server as presence, messages between agents as `name@container`, identifiers derived from the names for the containers and agents of the C#. |
| `Socket.{h,cpp}` | Blocking TCP connection on POSIX sockets or Winsock, for one reading thread. |
| `CMakeLists.txt` | The library `CPPActressMAS_actressmas` over the core (`CAM_CORE_TARGET`), and `ws2_32` on Windows. |

The vectors captured from the C# are in the core, under `tests/unit/vectors/envelope/actressmas/v1/`. The tests run
against a relay that follows the rules of the C# server (`tests/support/ActressMasRelay.hpp` of the core);
`Examples/tests/tools/csharp-ref/csharp-ref.sh e20cpp` runs the port of the E20 example against the C# server itself.
