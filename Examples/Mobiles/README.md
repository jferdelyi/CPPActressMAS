# Examples: several environments

Ports of the ActressMAS v3.1 `E20` examples. In C# each container is a separate program connected to a central
server; here the environments of one program meet on the loopback of the process by default, and a network protocol
can be given in argument.

| File | Executable | C# example | What it shows | Port |
|---|---|---|---|---|
| `PingPong.cpp` | `MobilePingPong` | E20/RemoteMessages | A ping agent asks a pong agent of another environment for information, by name; the pong agent answers twice. | partial: transparent addressing instead of `agent@container` |

It takes `[protocol [host [port]]]`: `loopback`, `zenoh`, `mqtt` or `mqtts`, then the meeting point, by default
`127.0.0.1` and the port of the protocol (for example `MobilePingPong zenoh 127.0.0.1 17447` or `MobilePingPong mqtt`). With Zenoh, the
first environment listens on the meeting point and the others connect to it. Between the environments of one program the
traffic stays on the loopback: the network serves other programs, as shown in the comments of its `main`.
