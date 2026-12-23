<p align="center"><img src="https://github.com/jferdelyi/CPPActressMAS/assets/4105962/d6b7bd65-27ba-45fa-8e35-317113c2e05b" width="256"></p>

# <p align="center">CPPActressMAS</p>

<p align="center"><a href="https://github.com/jferdelyi/CPPActressMAS/actions/workflows/tests.yml"><img src="https://github.com/jferdelyi/CPPActressMAS/actions/workflows/tests.yml/badge.svg" alt="tests"></a></p>

A C++20 multi-agent framework based on the actor model, a port of [ActressMAS](https://github.com/florinleon/ActressMas) v3.1 (.NET). The aim of this project is to propose an easy-to-use multi-agent system in modern C++, with the behaviour of ActressMAS, its examples, and a network that is simple to set up.

**This project is currently under development and may contain bugs**.

## Platforms

- **macOS** (Apple Silicon, Apple clang): built and tested at every change.
- **Linux arm64** (Ubuntu 24.04 in a container, gcc 13 and clang 18): built and tested at every change, under AddressSanitizer and ThreadSanitizer too; also built and tested by the continuous integration on an arm64 runner (not tried on a Raspberry Pi itself).
- **Linux x86-64** (gcc and clang, Debug and Release, AddressSanitizer and ThreadSanitizer under gcc, the MQTT transport in one job, the Rust tools) and **Windows** (MSVC: the static library with the ActressMAS transport and the REST adapter, its unit, integration, oracle and structure tests, and the unit, integration and characterization tests under AddressSanitizer too; the shared library with the examples, two of them run; the transport benchmark, run once; the Rust tools against the C++ hosts): built and tested by the continuous integration (`.github/workflows/tests.yml`).
- **iOS** (arm64, iOS 16.3 or later) and **Android** (arm64-v8a, API 24 or later): the libraries are built by the continuous integration, the core and the ActressMAS transport, which needs no other library, without the MQTT and Zenoh transports; nothing runs on them yet (`ios` and `android` presets).

## Quick start

``` bash
git clone https://github.com/jferdelyi/CPPActressMAS.git
cd CPPActressMAS
git submodule update --init --depth 1
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
```

`git submodule update --init --depth 1` fetches only the pinned commit of each library (about 20 MB). `git clone --recursive` works too, but downloads every branch of nlohmann/json (about 180 MB). The configuration stops with that hint while the submodules are missing; once they are checked out, the build works offline.

Two agents that exchange three pings and pongs, in a sequential environment of at most ten turns:
``` cpp
#include <iostream>
#include <string>

#include <CPPActressMAS/Environment.h>

// Answers every message with "pong", to its sender
class Pong final : public cam::Agent {
public:
	explicit Pong(const std::string& p_name) : Agent(p_name) {}

	void action(const cam::MessagePointer& p_message) override {
		std::cout << format(p_message) << '\n';
		send(p_message->get_sender(), "pong");
	}
};

// Sends "ping" to the agent named "pong" at its setup, then after each answer; stops after the third one
class Ping final : public cam::Agent {
private:
	int m_answers = 0;

public:
	explicit Ping(const std::string& p_name) : Agent(p_name) {}

	void setup() override {
		send_by_name("pong", "ping");
	}

	void action(const cam::MessagePointer& p_message) override {
		std::cout << format(p_message) << '\n';
		if (++m_answers == 3) {
			stop();
		} else {
			send(p_message->get_sender(), "ping");
		}
	}
};

int main() {
	cam::Environment l_environment({.m_turns = 10, .m_mode = cam::EnvironmentMasMode::Sequential});
	l_environment.add<Ping>("ping");
	l_environment.add<Pong>("pong");
	l_environment.start();
	return 0;
}
```
It prints `[ping -> pong]: ping` and `[pong -> ping]: pong` three times each.

## Dependencies and licences

| Dependency | Version | How it is obtained | Used for | Licence |
|---|---|---|---|---|
| [nlohmann/json](https://github.com/nlohmann/json) | 3.12.0 | git submodule (`ThirdParty/json`) | the library: JSON contents, agent state, JSON envelope codec | MIT |
| [Tessil/ordered-map](https://github.com/Tessil/ordered-map) | 1.2.0 | git submodule (`ThirdParty/ordered-map`) | the library: agents in their order of insertion | MIT |
| [doctest](https://github.com/doctest/doctest) | 2.5.3 | git submodule (`ThirdParty/doctest`) | the tests only | MIT |
| libmosquitto ([Eclipse Mosquitto](https://github.com/eclipse-mosquitto/mosquitto) client library) | 2.1.4 | fetched and built by CMake from a pinned archive (SHA-256), with `CAM_TRANSPORT_MQTT` | the MQTT transport | EPL-2.0 or EDL-1.0 (BSD-3-Clause) |
| [cJSON](https://github.com/DaveGamble/cJSON) | 1.7.19 | fetched and built by CMake from a pinned archive (SHA-256), with `CAM_TRANSPORT_MQTT` | libmosquitto (its common code) | MIT |
| OpenSSL | 3 or 4 | the system (development headers), with `CAM_TRANSPORT_MQTT` | TLS of the MQTT transport (`mqtts://`) | Apache-2.0 |
| [cpp-httplib](https://github.com/yhirose/cpp-httplib) | 0.71.0 | fetched by CMake from a pinned archive (SHA-256), with `CAM_ADAPTER_REST`; one header, HTTP only | the REST adapter | MIT |
| [raylib](https://github.com/raysan5/raylib) | 6.2 | fetched and built by CMake from a pinned archive (SHA-256), with `CAM_EXAMPLES_GUI`; static | the examples with a window (`Examples/window`) | zlib; the code it embeds: GLFW (zlib) and single-file libraries under MIT, MIT-0, public domain or Apache-2.0 (its `src/external`) |
| [raygui](https://github.com/raysan5/raygui) | 5.0 | fetched by CMake from a pinned archive (SHA-256), with `CAM_EXAMPLES_GUI`; one header | the buttons of those windows | zlib |
| [zenoh-c](https://github.com/eclipse-zenoh/zenoh-c) and [zenoh-cpp](https://github.com/eclipse-zenoh/zenoh-cpp) | 1.7.1 exactly | the system, `find_package(zenohc)` and `find_package(zenohcxx)`, with `CAM_TRANSPORT_ZENOH` | the Zenoh transport | EPL-2.0 or Apache-2.0 |
| [serde_json](https://github.com/serde-rs/json) and its dependencies (itoa, memchr, serde_core, zmij) | 1.0.157 | cargo, pinned in `tools/Cargo.lock` | the Rust tools only (`tools/`): the JSON of the administration channel | MIT or Apache-2.0 (memchr: MIT or Unlicense; zmij: MIT) |
| [egui and eframe](https://github.com/emilk/egui) and their dependencies | 0.36.2 | cargo, pinned in `tools/Cargo.lock` | the windows of the console (`tools/cam-console`) and of the wanderers (`Examples/17-wanderers/cam-wanderers`) | MIT or Apache-2.0; their dependencies under permissive licences ([tools/README.md](tools/README.md#dependencies)) |
| [Zenoh](https://github.com/eclipse-zenoh/zenoh) (Rust), [rumqttc](https://github.com/bytebeamio/rumqtt), [rustls](https://github.com/rustls/rustls) and their dependencies | 1.7.1, 0.25.1, 0.23.47 | cargo, pinned in `tools/Cargo.lock` | the tools only: a namespace reached through Zenoh or an MQTT broker, TLS of `mqtts://` | EPL-2.0 or Apache-2.0; Apache-2.0; Apache-2.0 or ISC or MIT |
| Inter, JetBrains Mono, Lucide | 4.1, 2.304, 1.74.0 | files in `tools/cam-console/assets/fonts/` | the console and the wanderers: their text and their icons | SIL Open Font License 1.1; Lucide: ISC |

The core needs CMake 3.22 or later (3.25 for the presets) and a C++20 compiler, nothing else; the MQTT transport needs CMake 3.24 or later. The tests also use tools that are never linked: a Mosquitto 2 broker for the MQTT tests, and the .NET SDK, in containers, to produce the outputs of the C# originals the oracle tests compare with (`Examples/tests/tools/csharp-ref/`).

**Build options**: `BUILD_EXAMPLES` (ON in the presets but `msvc`, `ios` and `android`), `CAM_EXAMPLES_GUI` (the examples that open a window, with raylib and raygui; ON by default, built with `BUILD_EXAMPLES`; OFF in the `bench` preset; under Linux they need the development packages of X11 and OpenGL), `CAM_BUILD_TESTS` (ON when the project is the top-level project; OFF in `ios` and `android`), `BUILD_BENCH` (ON in the `bench` preset only), `BUILD_SHARED_LIBS` (the core as a shared library, static otherwise; ON in the presets but `bench`, `msvc` and `ios`), `CAM_TRANSPORT_MQTT` and `CAM_TRANSPORT_ZENOH` (OFF by default; ON in the `debug`, `release`, `asan`, `tsan` and `coverage` presets), `CAM_TRANSPORT_ACTRESSMAS` (OFF by default; ON in the presets but `core` and `bench`), `CAM_ADAPTER_REST` (OFF by default; ON in the presets but `core`, `bench`, `ios` and `android`), `CAM_ADAPTER_MQTT` (ON with the MQTT transport). The presets of `CMakePresets.json` are `debug`, `release`, `core`, `asan`, `tsan`, `coverage` and `bench`, built in `build/<preset>`, and for the other platforms `msvc` and `msvc-asan` (Windows), `ios` and `android` (the libraries only). Every target of the project is built with `-Wall -Wextra -Wpedantic` under GCC and Clang. The library (`CPPActressMAS::CPPActressMAS`) depends on no network library: each network transport and each adapter is a library of its own over it, behind its option (`CPPActressMAS_mqtt`, `CPPActressMAS_zenoh`, `CPPActressMAS_actressmas`, `CPPActressMAS_mqtt_adapter`, `CPPActressMAS_rest_adapter`), and `CPPActressMAS_transports` holds those of the build. A program links `CPPActressMAS_transports` and calls `cam::transports::enable_all()` ([`transport/all/Transports.h`](transports/transport/all/Transports.h)) before its first connect; `Environment::connect()` then selects a transport by the protocol of the network of the environment, and refuses one that is not registered (`NotSupported`). The former `cam_transport` target remains as an alias of the core.

**Release**: CMake's own optimization flags, with link-time optimization where the toolchain supports it (through CMake: `/GL` and `/LTCG` under MSVC, `-flto=auto` under GCC, `-flto=thin` under Clang), in the multi-configuration generators too. The binaries run on any machine of their architecture; `-DCAM_NATIVE_ARCH=ON` compiles them for the building machine only (`-march=native`, GCC and Clang).

**From another CMake project**: install the core (`cmake --install build/release --prefix <folder>`; `CAM_INSTALL`, ON when the project is the top-level project) and find it, or take the sources with `FetchContent` or `add_subdirectory`; the targets have the same names both ways:

``` cmake
find_package(CPPActressMAS CONFIG REQUIRED)  # CMAKE_PREFIX_PATH=<folder>
target_link_libraries(my_program PRIVATE CPPActressMAS::CPPActressMAS)
```

The package holds the core alone, shared or static as it was built (`BUILD_SHARED_LIBS`): its library and its public headers, those of [`include/CPPActressMAS`](include/CPPActressMAS/README.md) (`#include <CPPActressMAS/Environment.h>`); its sources and its internal headers are in [`src/CPPActressMAS`](src/CPPActressMAS/README.md). The packages of nlohmann/json and tsl/ordered-map, which its headers include, are installed with it and found by it; a project that has its own targets of them (`nlohmann_json::nlohmann_json`, `tsl::ordered_map`) before it adds the core keeps them. The transports and the adapters are not installed yet. Under MSVC, the shared library exports all its functions (`WINDOWS_EXPORT_ALL_SYMBOLS`).

## Using the library

The full documentation of each class is in its header: [`Environment.h`](include/CPPActressMAS/Environment.h), [`Agent.h`](include/CPPActressMAS/Agent.h), [`Message.h`](include/CPPActressMAS/Message.h).

**The environment** (`cam::Environment`) runs the agents turn by turn. It is built from a configuration written with designated initializers: `m_turns` (0 for no limit), `m_mode`, `m_delay_after_turn` (ms), `m_seed`, `m_random`, `m_run_setup_separately` (`false` runs the setup of an agent in the same turn as its first see and action), `m_stop_if_empty` (`false` keeps an environment with no agent running, see below), `m_admin` (`false` turns off the administration channel, see below), and, for the network, `m_network` and `m_endpoint`. The modes are those of ActressMAS: `Parallel` (the agents of a turn run on several threads), `Sequential` (in their order of insertion) and `SequentialRandom` (in an order drawn at each turn). `start()` runs the simulation until the last turn or until no agent is left; `continue_simulation(n)` runs it further; `stop()`, from any thread, ends it at its next turn boundary. An exception thrown by an agent leaves `start()` as in ActressMAS: at once in the sequential modes, and in `Parallel` mode once every agent of the turn has run, together with those of the others, in a `cam::AggregateException`. An environment of your own may override `turn_finished(turn)` and `simulation_finished()`.

| Environment | |
|---|---|
| `add<T>(args...)` | creates an agent of type `T` with these arguments, returns its id (`cam::AgentId`); it is reached at once by every send and search and runs from the next turn |
| `remove(id)` | removes an agent (at the next turn boundary while a simulation runs) |
| `agents_count()`, `all_agents()`, `get_agents_by_name(name)`, `get_first_agent_by_name(name)`, `get_agent_name(id)`, `random_agent()` | finds the agents; the first agent of a name is the one a send by name reaches |
| `set_global_data(key, value)`, `get_global_data()`, `get_global_data(key)` | data shared with the agents, from any thread |
| `send(...)`, `send_by_name(...)`, `broadcast(...)` | sends from outside the agents |
| `ask(id, content, timeout)`, `ask_by_name(name, content, timeout)` | asks an agent from outside and gives its reply as a `std::future` (see below) |
| `ask_environment(id, request, timeout)` | asks another environment through the administration channel (see below) |
| `stop()` | ends the simulation at its next turn boundary, from any thread |

**An agent** (`cam::Agent`) is a class of your own that overrides some of its phases: `setup()` at its first turn, then at each turn `see(observables)` when it uses observables, `action(message)` for each message received, or `default_action()` when none came. It sends with `send(id, content)`, `send_to_many(ids, content)`, `send_by_name(name, content)`, `send_by_fragment_name(fragment, content)` and `broadcast(content)` (`{.m_include_sender = true}` in its options to receive its own copy), lists the agents with `all_agents()`, checks a destination with `can_move(environment id)` before `move()`, and leaves the simulation with `stop()`. `get_id()`, `get_name()` and `get_environment()` give its identity and its environment.

**A message** (`cam::Message`, received as a `cam::MessagePointer`) carries a text, a JSON value or bytes: `kind()`, `as_text()`, `as_json()`, `as_bytes()` (`content()` gives a JSON view of any of them). `get_sender()` and `get_sender_name()` give its sender; `parse()`, `parse_rest()` and `parse_one()` split a text content into an action and its parameters, as the `Parse` and `Parse1P` of ActressMAS do.

**Observables**: an agent created with `Agent(name, true)` publishes its observable properties in `(*m_observables)["key"] = value` and receives, in `see()`, those of the other agents that its `perception_filter()` keeps. The others see a copy published at the end of each of its turns: in a sequential turn, what the agents that ran before wrote, as in ActressMAS; in a `Parallel` turn, never a table being written.

**Request-reply from outside.** A service asks an agent from its own thread and waits for the reply: `ask()` sends the request with a reply address of its own as sender, and the agent answers it as it answers anyone, by `send(p_message->get_sender(), ...)`, in this environment or in another one of the process, of the machine or of the network. The future gives the reply, or an error: `UnknownDestination` at once when no environment hosts the agent (or, with the local scope, when none has that name), `Timeout` once the deadline has passed (checked at each turn boundary), `Cancelled` when the environment ends first. A reply that comes too late is dropped and counted (`statistics().m_unknown_destination`). It is for the outside of the agents: an agent that waits for a future during its turn holds the simulation.
``` cpp
// the environment runs in another thread (start()); its agent "sensor" answers send(p_message->get_sender(), json{...})
auto l_reply = l_environment.ask(l_sensor_id, std::string("reading?"), std::chrono::seconds(2));
if (const auto l_result = l_reply.get(); l_result) {
	std::cout << l_result.value()->as_json() << std::endl;   // the reply
} else {
	std::cout << cam::transport::to_string(l_result.error().m_code) << std::endl;   // unknown destination, timeout...
}
```
The example [`06-ask`](Examples/06-ask/README.md) is a complete one.
**An environment with no agent** ends its simulation, as in ActressMAS. With `m_stop_if_empty = false`, it runs no turn and sleeps until something arrives (an agent added from another thread or arriving by migration, a message, a request or its reply), then runs its turns again; `stop()` ends it. A service keeps running that way without an agent to keep it alive; a tool that only asks agents elsewhere is a client (below).

**A client** (`cam::Client`, [`Client.h`](include/CPPActressMAS/Client.h)) is a program that talks to agents without hosting any: a tool, a console, a gateway that only relays. Built from a `NetworkConfig`, it joins the namespace at once and leaves it when destroyed; it offers `ask`, `ask_by_name`, `ask_environment` and `environments()`. It is a member of the space, not an environment: no list of environments shows it, no hook is called for it, and neither an administration request nor an agent on the move reaches it. A program that hosts agents needs none: it plugs what it wants on its environment, an HTTP server or a field protocol, through `ask` when the outside asks and `send` when the outside pushes.

**Administration.** Every environment answers, at its turn boundary and without disturbing its agents, the requests of the administration channel: what it is, its agents, one agent with its observables and saved state, the agent types it accepts; and, for a client allowed to act, pause, a turn at a time, resume, add, remove or move an agent. The machine acts, the network and the adapters read, unless `EnvironmentConfig::m_admin_rights` or `attach()` say otherwise. A program pauses an environment itself with `pause()`, `step(n)` and `resume()`, from any thread. A request is a JSON value sent with `ask_environment`; the answer takes its content encoding. The protocol, for clients in any language, is in [`docs/ADMIN.md`](docs/ADMIN.md); `EnvironmentConfig::m_admin = false` turns it off. The example `10-admin` reads a running site through a client (`cam::Client`), and `Admin serve` keeps the site running for the tool `cam` ([Examples/10-admin/README.md](Examples/10-admin/README.md)).

**Adapters.** An adapter ([`Adapter.h`](include/CPPActressMAS/Adapter.h)) connects an environment, or a client, to an external bus: the bus pushes to the agents and asks them through its context, the agents act on the bus by sending to it. It has the id and the name of an agent, reachable from any environment, but no turns, no broadcasts, and does not count as an agent; it receives at the turn boundary. `Environment::attach` and `detach` (and the same on `cam::Client`). The MQTT adapter (`cam::MqttAdapter`, option `CAM_ADAPTER_MQTT`) maps topics to agents and answers MQTT 5 requests; the REST adapter (`cam::RestAdapter`, option `CAM_ADAPTER_REST`) maps HTTP paths to agents, on 127.0.0.1 by default. A route to the name `cam-admin`, reserved, reaches the administration service of the environment: any adapter exposes it. The example `11-adapter` puts one supervisor of charging stations behind a REST adapter (`Adapter`) or an MQTT adapter (`AdapterMqtt`). The model and the contract are in [`docs/ADAPTERS.md`](docs/ADAPTERS.md).

**Randomness**: the random order and `random_agent()` draw from the seed of the environment (`seed()`), with `RandomEngine::Mt19937` (the same numbers with every standard library) or `RandomEngine::DotNet` (the numbers of the seeded `System.Random` of .NET, so that a port follows the order of its C# original).

## Network

An environment opens no network until it is given one. Without any configuration, the environments of one machine reach each other through the loopback once started (namespace `default`; `is_connected()` stays false), whether they share a process or not: in memory within a process, through local sockets between the processes of the user (Unix domain sockets, `AF_UNIX` under Windows too), with no network and nothing to install. Alone there, an environment answers as offline. As the domain 0 of ROS 2, two programs of one machine meet in `default`: name a namespace to keep them apart. The processes meet in a rendezvous folder, `/tmp/cam-<user id>/<namespace>/` (the temporary folder of the user under Windows), which `CAM_LOCAL_DIR` replaces; a process that cannot use it keeps the loopback to itself. Its network is a `cam::NetworkConfig` ([`NetworkConfig.h`](include/CPPActressMAS/NetworkConfig.h)), in `EnvironmentConfig::m_network` or through `set_network()`: a protocol (`None` by default, `Loopback`, `Zenoh`, `Mqtt`, `Mqtts`, `ActressMas`; `cam::protocol_of` reads one from its name, `"zenoh"`), the host (`127.0.0.1` by default) and the port (0: that of the protocol, 7447 for Zenoh, 1883 for MQTT, 8883 for MQTTS, 5000 for ActressMAS) of the meeting point, the namespace (`default`), the codec, and the options of a protocol (MQTT version, credentials, TLS files, ActressMAS container). The namespace serves the loopback and the transport alike: environments of another namespace never meet, and an invalid one (`[a-z0-9-]{1,32}`) is refused at construction (`std::invalid_argument`). With a protocol, the environment connects at its first start(), or earlier by `connect()`; without one, `connect()` refuses. A protocol is available when its transport is compiled in the library (`Loopback` always, `Zenoh` with `CAM_TRANSPORT_ZENOH`, `Mqtt` and `Mqtts` with `CAM_TRANSPORT_MQTT`, `ActressMas` with `CAM_TRANSPORT_ACTRESSMAS`). With Zenoh, MQTT or MQTTS, the environments of one machine in the same namespace still reach each other through the loopback, and the network serves the other machines (a round trip between two processes of a Mac: about 14 µs through the loopback, 115 µs through Zenoh); the environments of one process with the same network (protocol, meeting point, namespace, options) share one transport, so a process is one node there, with one connection (one Zenoh session, one MQTT client); a transport given by hand (`connect(transport)`) or by a factory (`set_transport_factory`) is used alone, which keeps two environments of one process on the network (tests, benchmarks). Zenoh is the recommended network transport: peers talk to each other without a broker; the first process listens on the meeting point and the others, which cannot listen there, connect to it:
``` cpp
CAM_AGENT_TYPE(MyMobileAgent);  // after the class, at global scope: its wire name, for programs that only receive it

cam::transports::enable_all();  // once, before the first connect: the network transports of this build (CPPActressMAS_transports)
// every peer of the simulation, in every program: the first one listens on 127.0.0.1:7447, the others connect to it
cam::Environment l_environment({.m_network = {.m_protocol = cam::Protocol::Zenoh, .m_namespace = "my-simulation"}});
l_environment.add<MyMobileAgent>("traveller");  // add<T>() also names the type automatically
l_environment.start();                           // connects first; throws cam::transport::TransportError if it cannot
// on several machines: .m_host = the address of the machine of the first peer
// MQTT broker instead: {.m_protocol = cam::Protocol::Mqtt, .m_host = "broker.local", .m_namespace = "my-simulation"}
// several environments of one machine, in one process or several: nothing to configure; {.m_namespace = "my-simulation"} isolates them
// to connect earlier and get a Result instead: if (const auto l_result = l_environment.connect(); !l_result) { ... }
```
Migration needs the wire name of the agent type in both programs: `add<T>()` gives a type of a named namespace its qualified C++ name, `CAM_AGENT_TYPE(T)` fixes it for a program that only receives `T`, and `EnvironmentConfig::m_accepted_agent_types` restricts what an environment accepts.
Zenoh: no multicast scouting, so an environment only talks to its meeting point; presence relies on Zenoh liveliness, and the death of a process takes its environments offline for everyone. A transport opened by hand with `cam::transport::open(url)` takes the options of its URL (`zenoh://[host:port][/namespace][?options]`: `mode=peer|client`, `listen=tcp/host:port`, several comma separated, `connect=tcp/host:port`, `scouting=multicast`; see [`Facade.h`](include/CPPActressMAS/transport/Facade.h)), then `environment.connect(transport)`.

**Envelope codecs.** Every envelope on the wire starts with a 4-byte header (magic, codec id, version) and is encoded by the codec of the transport, chosen by `NetworkConfig::m_codec` (`codec=` in a URL of `transport::open`) and the same for every environment of a namespace: `protobuf` (default) is the proto3 wire format of [`include/CPPActressMAS/transport/codec/envelope.proto`](include/CPPActressMAS/transport/codec/envelope.proto), written and read by the project itself without libprotobuf, so any proto3 implementation given that file can talk to it; `compact` is a fixed little-endian layout; `json` is readable UTF-8 JSON (a text content travels in clear), for debugging and the simplest clients. The binary vectors of each codec are under `tests/unit/vectors/envelope/<codec>/v1/`; the protobuf ones were checked against `protoc`.

**Message content.** Locally nothing is encoded: a JSON value is shared by the receivers of a broadcast. On the wire a text travels as UTF-8, bytes as they are, and a JSON value in the binary encoding of the send options (`cam::ContentEncoding`: MessagePack by default, or CBOR, BSON, UBJSON, BJData, JSON text). `send(receiver, "hello")` sends a text; `send(receiver, json{{"k", 1}})` a JSON value; `send(receiver, bytes, size)` raw bytes.

**ActressMAS.** `{.m_protocol = cam::Protocol::ActressMas, .m_host = ..., .m_container = "<container>"}` (port 5000 by default) connects an environment to the `ContainerServer` of ActressMAS v3.1, the server of the C#, as a container of that name: C++ and C# agents talk to each other. It is the basic protocol of the C#, with its qualities and its defects: one environment per container, the list of the server as presence (every 3 s with the C# server; `connect()` waits for the first one), no acknowledgement, no order between two messages of a container (the C# server relays each one on a thread of its pool), no reconnection. An agent of another container is `name@container`: `send_by_name("pong@Container2", ...)` with the network scope goes to that container, a name without `@` goes to every other container (one without that agent drops it, as in C#), a reply by id goes back to its sender, and a message from another container is signed `name@container`, as in C#. Texts travel as they are, a JSON value as its text, bytes as `base64:` and their base64. Migration, broadcast and fragments of names are not part of the protocol: they are refused (`NotSupported`) and counted.

The example `09-network` runs its two processes on the machine bus without argument and takes a network after the role, `[zenoh|mqtt [host [port]]]` (for example `Network pong zenoh`, [Examples/09-network/README.md](Examples/09-network/README.md)); between the environments of one program, the traffic stays on the loopback.
Messages by id reach a remote agent through the directory of the connected environments; `send_by_name`, `send_by_fragment_name` and `broadcast` stay local unless the last parameter asks for the network scope (a `cam::transport::SendOptions` with `m_scope = cam::transport::Scope::Network`). Everything received from the network is applied at the turn boundary. An agent moves to another environment with `move(environment_id)`: its state (`save_state()`, `load_state()`), its observables and its pending messages travel with it, and it runs `setup()` again on arrival. Its origin keeps it apart, out of its turns, until the destination proves that it started: a confirmation lost on the way, or either environment stopped during the move, no longer loses the agent, and an environment left empty waits for that proof before it ends ([docs/PROTOCOL.md](docs/PROTOCOL.md#migration)). The environments of one process with the same network share one transport, as do the environments given one transport by hand (`cam::transport::open(url)`, then `environment.connect(transport)`): they form one node with one connection. `cam::transport::open` shares its transports in the process by scheme, namespace and meeting point (the same key with another codec, other credentials or other TLS settings is refused); `cam::transport::open_unshared(url)` opens a transport of its own (two nodes in one process, tests, benchmarks). Statistics of the transport side: `environment.statistics()`; the other environments: `environment.environments()`.

### Adding a transport

A transport implements `cam::transport::Transport` (`include/CPPActressMAS/transport/Transport.h`): `open`, `close`, `attach`, `detach`, `publish`, `capabilities`, `config`, `node_id`, `codec`, `name`. The core asks little of it:
- `publish(sender, address, envelope)` is called at the turn boundary for every envelope leaving an environment; `EndpointRegistry::deliver_locally` serves the environments of the same transport directly, the rest is encoded with `codec()` and sent to the address (`env/<id>/in`, `env/<id>/agent`, `env/<id>/presence`, `all/in`, see `Address::to_key`).
- Whatever arrives is handed to the endpoint of the target environment with `Endpoint::deliver(address, bytes)` (or an already decoded `Envelope`), from any thread: the core applies it at its next turn boundary. Presences (`Presence` envelopes) make the other environments known; connection changes go through `Endpoint::push_event`.
- `capabilities()` says honestly what the transport guarantees; the core only needs `pubsub` or a way to reach every known environment.

Two ways to plug it in:
- **In your program**, without touching the library: hand the environment the transport directly, in the namespace of its network; or give it a factory, which receives the URL the environment builds from its network and may replace the transport of a protocol, falling back on the built-in ones for the others.
``` cpp
auto l_transport = std::make_shared<MyTransport>(cam::transport::TransportConfig{.m_namespace = "default"});
if (l_transport->open()) {
	l_environment.connect(l_transport);
}
// or: l_environment.set_transport_factory([](const std::string& p_url, cam::transport::TransportConfig p_config)
//		-> cam::transport::Result<std::shared_ptr<cam::transport::Transport>> {
//	if (p_url.rfind("mqtt://", 0) == 0) { ... return my MQTT transport ... }
//	return cam::transport::open(p_url, std::move(p_config));   // loopback, zenoh...
// });
```
- **In the library**: a library of its own over the core, `CPPActressMAS_<name>` in `transports/transport/<name>/`, which links `CPPActressMAS::CPPActressMAS` and defines `CAM_TRANSPORT_<NAME>=1` for its users; an option `CAM_TRANSPORT_<NAME>` in the root `CMakeLists.txt` and its `add_subdirectory` in `transports/CMakeLists.txt`; an `enable()` that registers its scheme (`cam::transport::register_scheme`, [`Facade.h`](include/CPPActressMAS/transport/Facade.h)), called by `cam::transports::enable_all()` (`transports/transport/all/`); for an environment to reach it through its network rather than a URL, its value of `cam::Protocol` and its name in `cam::protocol_of` (`NetworkConfig.h`), and its URL in `Member::connect_network()` (`src/CPPActressMAS/detail/Member.cpp`); a network test with its CTest label that exits with code 77 when its server is missing. The transports of [`transports/`](transports/README.md) (`mqtt/`, `zenoh/`, `actressmas/`) are complete examples; a whole transport in 150 lines, over a network made of memory, is in [`Examples/usages/transport.cpp`](Examples/usages/transport.cpp).

## Tests

One folder of `tests/` per type of test, one CTest label per type: `unit`, `integration`, `network`, `characterization`, `iso` (the C# examples ported as they are, compared with the output of the C# originals), `examples`, `rust` (the Rust tools against a C++ environment, when cargo is found), `structure` (the layout of the repository, its headers, its installation) and `perf`; the tests of a transport or an adapter also carry its label (`mqtt`, `zenoh`, `actressmas`, `rest`). How to run them, by hand and on each platform: [tests/README.md](tests/README.md).
The rules of a change (the gate, the ratchet, the tests, the format, the commits): [CONTRIBUTING.md](CONTRIBUTING.md).
``` bash
cmake --workflow --preset debug        # every test
cmake --workflow --preset iso          # one type
tests/run.sh asan unit iso             # types under a sanitizer preset
```

## Examples

`Examples/` holds 17 short programs, built with `-DBUILD_EXAMPLES=ON` and numbered in the order they are read; each shows one idea and has its README ([Examples/README.md](Examples/README.md)):
- **the basics**, `01-hello` to `07-save-restore`: an agent, its messages, its observables, a request from outside, its saved state;
- **several programs**, `08-migration` to `11-adapter`: an agent that moves, two processes on a network, the administration channel, an external bus;
- **whole models**, `12-contract-net` to `16-fire-patrol`: a protocol between agents, the game of life, predators and prey, reactive explorers, a BDI agent, four of them in a window;
- **a window joined from outside**, `17-wanderers`: the agents of four environments drawn by another program, `cam-wanderers`, in Rust, and moved by drag and drop ([Examples/17-wanderers/README.md](Examples/17-wanderers/README.md)).

They run offline; `09-network` also goes through a network when one is given.

**The reference** says what each function of the public headers does and shows a usage of it, taken from an example or from [`Examples/usages/`](Examples/usages/README.md): every usage is compiled and tested. Its first page goes from what you want to do to the functions that do it. It needs Doxygen (1.18.0 is the version the CI checks it with):
``` bash
cmake --preset debug && cmake --build --preset debug --target cam_docs   # then open build/debug/docs/html/index.html
```

Every example project of ActressMAS v3.1 that runs agents (33 of them; the two servers of its remote example have no environment) is also ported line by line, its bugs included, in `Examples/tests/iso/ports/`: the `iso` tests run the ports and compare their output with the output of the C# originals ([Examples/tests/iso/README.md](Examples/tests/iso/README.md)).

## Tools

`tools/` holds the tools, in Rust ([tools/README.md](tools/README.md)). They look at a running system without writing code, through the administration channel ([docs/ADMIN.md](docs/ADMIN.md)), the command line and the console drive it too, and they join a namespace on the loopback of the machine (macOS, Linux and Windows), as `cam::Client` does.

- `cam`, the command line; its commands follow `ros2`: a noun then a verb. On the machine by default, or through the network of a program with `--url` (Zenoh, MQTT): `cam --url zenoh://10.0.0.2:7447/site env list`. It acts from the machine: `cam env pause site`, `cam agent move site sensor-1 labo`, `cam msg send site sensor-1 hello`.
- `cam-console`, the console: a window with the overview of the namespace (environments, agents, messages per second, losses), its environments, its agents, one agent in detail (observables, saved state), and the checks of `cam doctor`; it pauses an environment, plays it turn by turn, adds, moves and removes an agent (once confirmed), sends it a message; light or dark, French or English, every control named for the screen readers ([tools/cam-console/README.md](tools/cam-console/README.md)).
- `cam-wanderers`, the window of the wanderers example: the environments as zones, the agents as dots at their positions; an agent dragged to another zone moves there; a wanderer under the pointer stops; a box opens the walls between the zones ([Examples/17-wanderers/README.md](Examples/17-wanderers/README.md)).

``` bash
cargo build --release --manifest-path tools/Cargo.toml     # Rust 1.100 or later; tools/target/release/cam, cam-console and cam-wanderers
cam -n my-simulation env list                             # the environments of a namespace
cam -n my-simulation agent list site                      # the agents of one, then one agent: agent info site sensor-1
cam -n my-simulation doctor                               # the rendezvous folder, the sockets, the links, the versions, the administration
cam-console -n my-simulation                              # the same, in a window
cam --url zenoh://10.0.0.2:7447/my-simulation env list    # a namespace of another machine, through Zenoh (or mqtt://)
```
Messages in English by default, in French with `--lang fr`; `--json` gives the raw answer to a script. The wire they speak, for a client in another language: [docs/PROTOCOL.md](docs/PROTOCOL.md).

## Benchmarks and performance

`tests/bench/` holds the measurement copies of the C# E30 benchmarks (PingPong, Skynet, SkynetNumeric), two models of Antelmi et al. (Wolf, Sheep and Grass; Flockers), the end-to-end transport benchmark and the envelope codec micro-benchmark ([tests/bench/README.md](tests/bench/README.md)):
``` bash
cmake --workflow --preset bench
build/bench/tests/bench/bench_PingPong --sequential --trials 3
```

Against ActressMAS v3.1 measured on the same machine (a series of 2026-10-27, the C++ at commit `fbe0735`, in a Linux arm64 virtual machine), the C++ is faster on every benchmark: ×4.8 on Skynet and SkynetNumeric, ×2.3 on PingPong, ×1.5 in parallel and ×3.2 in sequence on PingPong by pairs, from ×4.1 (1 000 agents) to ×1.6 (128 000 agents) on Wolf, Sheep and Grass, and from ×7.0 to ×2.1 on Flockers. The C++ has changed since that series, measured against itself only. Method, conditions and every number: [docs/PERFORMANCE.md](docs/PERFORMANCE.md).

## License

CPPActressMAS is distributed under the Eclipse Public License 2.0 ([LICENSE](LICENSE)). Every file of this repository, its build files, scripts and tests included, is under that licence unless the file, the README of its folder or this section says otherwise; the source files carry `SPDX-License-Identifier: EPL-2.0`. The libraries of `ThirdParty/` and those the build fetches keep their own licences ([Dependencies and licences](#dependencies-and-licences)).

It is a C++ port of [ActressMAS](https://github.com/florinleon/ActressMas) by Florin Leon: the framework follows its behaviour, and the ports of `Examples/tests/iso/ports/` follow the code of its examples line by line. The ActressMAS repository is distributed under the Apache License 2.0 (its `LICENSE` file, copied in [LICENSE-ActressMAS](LICENSE-ActressMAS)), while the C# files of its framework core (agents, environment, container and server) and most files of its examples carry a GNU General Public License notice that names no version. The data files copied from its examples, in `Examples/tests/iso/data/`, carry no notice of their own.

The benchmarks `tests/bench/Wsg.cpp` and `tests/bench/Flockers.cpp` port the Wolf, Sheep and Grass and the Flockers models of Antelmi et al., "Experimenting with Agent-Based Model Simulation Tools", *Applied Sciences* 13(1), 13, 2023, from [isislab-unisa/ABM_Comparison](https://github.com/isislab-unisa/ABM_Comparison), a repository distributed under the Apache License 2.0, where some of their C# files, adapted from an example of ActressMAS, keep its GNU General Public License notice. Their C# sources are not copied here: the reference harness of `Examples/tests/tools/csharp-ref/` compiles them from that repository.

The lock-free queue of `include/CPPActressMAS/detail/MPSCQueue.hpp` comes from [CppBenchmark](https://github.com/chronoxor/CppBenchmark) by Ivan Shynkarenka, where this file is in the public domain (Unlicense).
