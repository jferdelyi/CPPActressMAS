# The ActressMAS transport

Joins the server of ActressMAS v3.1, in C#, as one of its containers: agents in C++ and in C# talk to each other. The
server is not changed. Option `CAM_TRANSPORT_ACTRESSMAS`, library `CPPActressMAS_actressmas`,
`cam::transport::actressmas::enable()`. How to use it, and what the C# protocol does not have:
[docs/NETWORK.md](../../../docs/NETWORK.md#with-a-system-in-c).

| File | What it holds |
|---|---|
| `ActressMasTransport.h` | the transport: one TCP connection per container |
| `Socket.h` | that connection, on POSIX or Windows |

The wire format is in the core: `include/CPPActressMAS/transport/actressmas/ActressMasCodec.h`.

The tests use a relay that follows the rules of the C# server. To try the C# server itself:
`Examples/tests/tools/csharp-ref/csharp-ref.sh <work folder> e20cpp`.
