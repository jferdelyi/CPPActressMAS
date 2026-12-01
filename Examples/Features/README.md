# Examples: features of the C++ port

Examples without a C# original: what the C++ port adds, measured where it is a matter of speed.

| File | Executable | What it shows |
|---|---|---|
| `TransportRoundTrip.cpp` | `TransportRoundTrip` | Round trips by id between two environments of one program, with the round-trip time and the message rate: `TransportRoundTrip [round trips [protocol [host [port]]]]`, the loopback of the process without configuration by default. Environments configured with `EnvironmentConfig` (`m_network`, `m_endpoint`); with a protocol, connected before their threads start, and their traffic stays on the loopback. |
| `AskReply.cpp` | `AskReply` | A service that asks the agents of its environment from its own thread and waits for their replies (`Environment::ask_by_name`): three sensors answer, a question they do not understand ends at its deadline, a name nobody has fails at once; the environment runs with `m_stop_if_empty` off and ends on `stop()`. |
| `MqttAdapter.cpp` | `MqttAdapter` | An MQTT adapter between a site of charging stations on a broker and a supervisor agent: the stations push their power, the supervisor lowers a setpoint (it acts on the bus), an operator asks the state through MQTT 5 request and response. Needs a broker (`MqttAdapter [host port]`, or `CAM_MQTT_HOST` and `CAM_MQTT_PORT`); exits with 77 without one. Built with `CAM_ADAPTER_MQTT` |
| `RestAdapter.cpp` | `RestAdapter` | A REST adapter between HTTP clients and a site of charging stations watched by a supervisor agent: the stations push their power, the supervisor lowers a setpoint (it sets the value of a path, read by a GET), an operator asks the state, a tool reads the agents through the administration service. Listens on a free port of 127.0.0.1; the clients are played by cpp-httplib. Built with `CAM_ADAPTER_REST` |
| `AdminProbe.cpp` | `AdminProbe` | A client (`cam::Client`) looks at a running system through the administration channel: the environments of a namespace, their agents, the observables and saved state of one agent. Without argument, a site of three sensors of its own; `AdminProbe <namespace> [protocol host port]` looks at what runs in that namespace, on the loopback of the machine or through a network. |
| `SharedText.cpp` | `SharedText` | A long text broadcast to many receivers, copied for each one as a `std::string`, shared by all of them as a `cam::Text`, with the time of each. |

For the measured benchmarks of the library (protocol, series against the C#), see `tests/bench/`.
