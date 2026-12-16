# CPPActressMAS: core

The multi-agent core: environments, agents, messages and the turn loop, ported from ActressMAS (C#). This folder holds
the public headers of the core, those a program or a transport includes (`#include <CPPActressMAS/Environment.h>`), and
is all the core installs. Their sources, and the few headers only the core includes, are at the same paths in
[`src/CPPActressMAS/`](../../src/CPPActressMAS/README.md): `Environment.{h,cpp}` below is `Environment.h` here and
`Environment.cpp` there. At its root, the classes the user handles, with no network dependency; their internals (the
turn machinery, the queues and the memory) live in [`detail/`](detail/README.md), the communication between environments
in [`transport/`](transport/README.md) and the helpers that are not objects of the library in [`util/`](util/README.md).
The network transports and the adapters to external buses are libraries of their own, in
[`../transports/`](../../transports/README.md).

| File | Role |
|---|---|
| `Environment.{h,cpp}` | The environment: adds and removes agents, runs the turns (`start`) and holds them (`pause`, `step`, `resume`), delivers messages locally (by id, by name or fragment, broadcast), connects to the transport of its network (`connect`, `set_network`) and handles agent migration. |
| `Agent.{h,cpp}` | Base class of the agents: `setup`, `see`, `action`, `default_action`; `send`, `send_to_many`, `send_by_name`, `send_by_fragment_name`, `broadcast`, `move`, `can_move`, `all_agents`; the mailbox of incoming messages; the copy of its observables published for the others. |
| `AggregateException.{h,cpp}` | The exceptions thrown by the agents of a `Parallel` turn, thrown together once the turn is over, as `Parallel.Invoke` in the C#. |
| `AgentTypes.{h,cpp}` | Catalogue of the agent types of the process, for migration: the wire name of each type and a factory that builds an arriving agent. `add<T>()` names a type automatically (its qualified C++ name), `CAM_AGENT_TYPE(T)` names it for a program that only receives it, `Environment::register_agent_type<T>(name)` gives an explicit name; each environment may restrict the accepted types (`EnvironmentConfig::m_accepted_agent_types`). |
| `AgentId.{h,cpp}` | Identifier of an agent: at most 15 characters in 16 bytes, trivially copyable, hashed for the standard containers, written and read as a string (stream, JSON). |
| `Message.{h,cpp}` | A message: sender, receiver and a typed content (text, JSON value or bytes), read with `kind`, `as_text`, `as_json`, `as_bytes`; `MessagePointer`, the pointer that shares it, its counter inside the message; `Text`, an optional immutable text shared by the messages that carry it (read as text). |
| `NetworkConfig.h` | The network of an environment (`EnvironmentConfig::m_network`): its protocol (`None` keeps it on the loopback of the process), the meeting point of every protocol (`m_host`, `127.0.0.1`, and `m_port`, the port of the protocol when 0), its namespace (`default`), the codec, the MQTT version, credentials and TLS files, the ActressMAS container. With Zenoh, the environment listens on the meeting point when it can and connects there otherwise. `cam::protocol_of` reads a protocol from its name (`"zenoh"`), as a command line writes it. |
| `Client.{h,cpp}` | A client (`cam::Client`): a program that talks to agents and environments without hosting any (a tool, a console, a gateway); a member of the space with a thread of its own, not an environment: joined to a namespace at construction, left at destruction, announced as a client (no list of environments shows it, no handler is called for it, neither an administration request nor an agent on the move reaches it); `ask`, `ask_by_name`, `ask_environment`, `environments()`, `attach` and `detach` of adapters. |
| `Adapter.h` | The facade of the adapters (`cam::Adapter`, `cam::AdapterContext`): a bridge between an environment and an external bus, with the id and the name of an agent but no turns; the bus pushes and asks through the context, the agents act on the bus by sending to the adapter (`docs/ADAPTERS.md`). The MQTT adapter is in [`transports/adapter/mqtt/`](../../transports/adapter/mqtt/MqttAdapter.h), the REST adapter in [`transports/adapter/rest/`](../../transports/adapter/rest/RestAdapter.h). |
| `AdminRights.h` | The roles of the administration channel (`cam::AdminRole`: none, read, act) and the role of each origin of a request (`cam::AdminRights`, `EnvironmentConfig::m_admin_rights`): by default the machine acts, the network reads. |

## Notes
- **Identifiers**: an agent is named by a `cam::AgentId` (`AgentId.{h,cpp}`): at most 15 characters held in 16 bytes, copied, compared and hashed as two machine words; generated ones have 15 random base62 characters (about 89 bits), and a string literal such as `"ext"` converts when compiling. Environments, nodes and transfers use version 4 UUIDs (`util/Identifier.h`).
- **Turns**: a message posted during a turn may be handled in the same turn if its receiver has not run yet (as in ActressMAS). The `Parallel` mode runs every agent of a turn on the persistent threads of `detail/TurnPool.h`, which keeps the exceptions of the agents and throws them together at the end of the turn; the other modes use the calling thread only.
- **No network by default**: an environment opens no network until its network names a protocol (`NetworkConfig`: Zenoh or MQTT across processes). Without configuration, the environments of one process reach each other through the loopback once started (namespace `default`); `m_namespace` isolates them in a namespace of their own. With a network protocol, the environments of the process in the same namespace stay on the loopback and the network serves the others.
