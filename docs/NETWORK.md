# Linking programs

An environment opens nothing until you ask for it.

| Your programs are | What to do |
|---|---|
| one program, with several environments | nothing: they meet by themselves |
| several, on one machine | choose `Loopback` |
| several, on several machines | choose Zenoh or MQTT |
| with a system in C# | join its ActressMAS server |

Example: [09-network](../Examples/09-network/README.md).

## On one machine

The environments of a program meet when they start, in memory. Those of several programs meet when each program asks
for it, through local sockets:

``` cpp
cam::Environment l_environment({.m_network = {.m_protocol = cam::Protocol::Loopback}});
```

Only the programs of the same user meet. One environment that asks opens its namespace for the whole program: the
others see its other environments of that namespace too.

They all meet in the namespace `default`. **Name a namespace to keep two systems apart**: `.m_namespace =
"my-simulation"`.

- The processes meet in `/tmp/cam-<user id>/<namespace>/`, in the temporary folder of the user under Windows, or in the
  folder that `CAM_LOCAL_DIR` names. A process that cannot use it stays alone.
- Without a protocol, `is_connected()` stays false.
- A namespace holds 1 to 32 characters among `a` to `z`, `0` to `9` and `-`; another one is refused.

## On several machines

Link `CPPActressMAS_transports`, call `enable_all()` once, and name a protocol:

``` cpp
cam::transports::enable_all();
cam::Environment l_environment({.m_network = {.m_protocol = cam::Protocol::Zenoh,
											  .m_host = "10.0.0.2",
											  .m_namespace = "my-simulation"}});
l_environment.start();   // connects first; throws cam::TransportError when it cannot
```

| Protocol | Meeting point | Port | Built with |
|---|---|---|---|
| `Zenoh` | the first program that listens there; the others connect to it, no broker | 7447 | `CAM_TRANSPORT_ZENOH` |
| `Mqtt`, `Mqtts` | an MQTT broker, without or with TLS | 1883, 8883 | `CAM_TRANSPORT_MQTT` |
| `ActressMas` | an ActressMAS server | 5000 | `CAM_TRANSPORT_ACTRESSMAS` |

Zenoh is the fastest. Both encrypt, with certificates: [CERTIFICATES.md](CERTIFICATES.md). **Without them, whoever finds the
address reads and joins**: [SECURITY.md](../SECURITY.md).

- `connect()` joins earlier, and gives a `Result` instead of throwing.
- The programs of one machine still talk through local sockets, faster; the network serves the others.
- The environments of a process that have the same network share one connection.
- When a process dies, its environments go offline for the others.
- Zenoh discovers nothing by itself: a program only talks to its meeting point (`scouting=multicast` in a URL changes it).

## Reaching the others

By id, a message finds its agent wherever it is. **By name, by fragment or to all, it stays in its environment**, unless
you ask for the network:

``` cpp
send_by_name("supervisor", "ready", {.m_scope = cam::Scope::Network});
```

What arrives is given to the agents between two turns. `environments()` lists the others, `statistics()` counts what was
sent, received and lost.

Programs do not start at the same moment. `wait_for_environment("name", timeout)` returns when another environment has
joined, and says so if it never came. An agent does not wait: `find_environment("name")` tells it whether it is there.

## Moving an agent

`move(environment_id)` sends an agent away with its state (`save_state()`, `load_state()`) and the messages it has
not read. It runs `setup()` again on arrival. Example: [08-migration](../Examples/08-migration/README.md).

Its origin keeps it aside until the destination proves that it started. A message lost on the way, or an environment
stopped meanwhile, does not lose the agent. What a crash may lose: [PROTOCOL.md](PROTOCOL.md#migration).

Both programs must know its type:

| In the program | What to write |
|---|---|
| that adds such agents | nothing: `add<T>()` names the type |
| that only receives them | `CAM_AGENT_TYPE(T)`, after the class, outside any namespace |
| that accepts only some types | their list, in `EnvironmentConfig::m_accepted_agent_types` |
| that receives agents from a network | `register_agent_type<T>()` on its environment: nothing enters from there otherwise |

## With a system in C#

`{.m_protocol = cam::Protocol::ActressMas, .m_host = "...", .m_container = "Container1"}` joins the `ContainerServer` of
ActressMAS v3.1 as a container of that name. Agents in C++ and in C# then talk to each other.

- An agent elsewhere is `name@container`: `send_by_name("pong@Container2", ...)`, with the network scope. Without `@`,
  the message goes to every other container.
- A text travels as it is, a JSON value as its text, bytes in base64 after `base64:`.
- One environment per container. The list of the others comes from the server, every 3 seconds; `connect()` waits for
  the first one.
- `is_connected()` turns false when the server is lost. The protocol has no way back: `disconnect()`, then `connect()`.

**What works between C++ and C#**, tried with the original server and its three examples with containers, under Mono:

| Between C++ and C# | |
|---|---|
| See the other containers come and go | yes |
| Send a text to `name@container`, answer its sender | yes, both ways |
| Send JSON or bytes | as text |
| Ask with `Agent::ask`, once the agent in C# has written here | yes: the agent in C# has nothing to do but answer |
| Keep a `conversationId` | yes: `SendOptions::m_conversation_id`, `Message::conversation_id()` |
| A long text | yes, up to `m_max_envelope_bytes` in C++ (1 MiB); beyond, dropped and counted in the transport |
| Send an agent of C++ to a container in C# | no: `can_move` says so, `move` refuses, the agent stays |
| Receive an agent of C# | **no, and it is lost**: the C# lets it go without waiting for an answer |
| Broadcast, shared values, what the agents show | no, nor between two containers in C# |
| A proof of arrival, an order between two messages | no, as in C# |
| Encryption, several machines | no: the server in C# has neither, and listens on 127.0.0.1 |

A mobile agent in C# goes wherever `CanMove` says yes, and it says yes for a container in C++: keep the name of that
container out of its list.

**Between environments in C++**, use the loopback, Zenoh or MQTT instead: they have all of it.

## On the wire

| Codec | What it is |
|---|---|
| `Protobuf`, the default | the format of [`envelope.proto`](../include/CPPActressMAS/transport/codec/envelope.proto), the smallest and the fastest |
| `Compact` | fixed fields, no dependency |
| `Json` | readable, to debug |

Every environment of a namespace uses the same one (`NetworkConfig::m_codec`). Nothing is encoded inside a process. A JSON
value travels in MessagePack, or in the encoding of `SendOptions::m_encoding`. The whole protocol:
[PROTOCOL.md](PROTOCOL.md).

## A transport opened by hand

`cam::transport::open(url)` opens a transport from a URL; give it to `environment.connect(transport)`. Its options are in
[`Facade.h`](../include/CPPActressMAS/transport/Facade.h), such as `zenoh://?listen=tcp/127.0.0.1:7447&ns=name`.

- `open` shares it in the process: the same URL gives the same transport. With other settings for the same meeting
  point, it is refused.
- `open_unshared` never shares: two nodes in one process, for a test.

## Adding a transport

Derive from [`cam::transport::Transport`](../include/CPPActressMAS/transport/Transport.h). A whole one, over a network made of
memory, is in [`Examples/usages/transport.cpp`](../Examples/usages/transport.cpp).

- **`publish(sender, address, envelope)`** is called for each envelope that leaves. `EndpointRegistry::deliver_locally`
  serves the environments of the process; encode the rest with `codec()` and send it to `Address::to_key`.
- **What arrives** goes to `Endpoint::deliver(address, bytes)`, from any thread. The core applies it between two turns.
- **A connection lost or found again** goes through `Endpoint::push_event`.
- **`capabilities()`** says what the transport guarantees. The core only needs to reach every known environment.

**In your program**, give the transport to `connect(transport)`, or a factory to `set_transport_factory`: it receives the URL of
the environment and may call `cam::transport::open` for the protocols it leaves alone.

**In this repository**:

1. a library `CPPActressMAS_<name>` in `transports/transport/<name>/`, which defines `CAM_TRANSPORT_<NAME>=1` for its users;
2. an option `CAM_TRANSPORT_<NAME>` in the root `CMakeLists.txt`, its folder in `transports/CMakeLists.txt`;
3. an `enable()` that calls `cam::transport::register_scheme`, called itself by `cam::transports::enable_all()`;
4. for `NetworkConfig`: its value in `cam::Protocol`, its name in `cam::protocol_of`, its URL in
   `Member::connect_network()` (`src/CPPActressMAS/detail/Member.cpp`);
5. a network test, which exits with 77 when its server is missing.
