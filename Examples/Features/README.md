# Examples: features of the C++ port

Examples without a C# original: what the C++ port adds, measured where it is a matter of speed.

| File | Executable | What it shows |
|---|---|---|
| `TransportRoundTrip.cpp` | `TransportRoundTrip` | Round trips by id between two environments of one program, with the round-trip time and the message rate: `TransportRoundTrip [round trips [protocol [host [port]]]]`, the loopback of the process without configuration by default. Environments configured with `EnvironmentConfig` (`m_network`, `m_endpoint`); with a protocol, connected before their threads start, and their traffic stays on the loopback. |
| `AskReply.cpp` | `AskReply` | A service that asks the agents of its environment from its own thread and waits for their replies (`Environment::ask_by_name`): three sensors answer, a question they do not understand ends at its deadline, a name nobody has fails at once; the environment runs with `m_stop_if_empty` off and ends on `stop()`. |
| `AdminProbe.cpp` | `AdminProbe` | A client (`cam::Client`) looks at a running system through the administration channel: the environments of a namespace, their agents, the observables and saved state of one agent. Without argument, a site of three sensors of its own; `AdminProbe <namespace> [protocol host port]` looks at what runs in that namespace, on the loopback of the machine or through a network. |
| `SharedText.cpp` | `SharedText` | A long text broadcast to many receivers, copied for each one as a `std::string`, shared by all of them as a `cam::Text`, with the time of each. |

For the measured benchmarks of the library (protocol, series against the C#), see `tests/bench/`.
