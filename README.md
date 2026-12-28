<p align="center"><img src="docs/images/logo.png" width="200" alt="The logo of CPPActressMAS"></p>

<h1 align="center">CPPActressMAS</h1>

<p align="center">
A multi-agent framework in C++20, based on the actor model.<br>
Agents that talk, move from one program to another, and can be watched while they run.
</p>

<p align="center"><a href="https://github.com/jferdelyi/CPPActressMAS/actions/workflows/tests.yml"><img src="https://github.com/jferdelyi/CPPActressMAS/actions/workflows/tests.yml/badge.svg" alt="Tests"></a></p>

![The console: the environments of a running system, their agents, and one agent in detail](docs/images/console.png)

CPPActressMAS is a port of [ActressMAS](https://github.com/florinleon/ActressMas) v3.1, written in C# by Florin Leon.
It keeps its behaviour, checked example by example against the original, and adds a network, tools and a console.

**Under development.** The API may still change, and there is no release yet.

## Quick start

You need git, CMake 3.25 or later and a C++20 compiler. Under Linux, the examples that open a window also need the
development packages of X11 and OpenGL; without them, add `-DCAM_EXAMPLES_GUI=OFF` to the third line.

``` bash
git clone https://github.com/jferdelyi/CPPActressMAS.git && cd CPPActressMAS
git submodule update --init --depth 1
cmake --preset core
cmake --build --preset core
build/core/Examples/Hello
```

The `core` preset needs no network library. The other presets, the options and each platform:
[docs/BUILDING.md](docs/BUILDING.md).

## Two agents that talk

``` cpp
#include <iostream>
#include <string>

#include <CPPActressMAS/Environment.h>

// Answers every message
class Pong final : public cam::Agent {
public:
	explicit Pong(const std::string& p_name) : Agent(p_name) {}

	void action(const cam::MessagePointer& p_message) override {
		std::cout << format(p_message) << '\n';
		send(p_message->sender(), "pong");
	}
};

// Asks once, then stops at the answer
class Ping final : public cam::Agent {
public:
	explicit Ping(const std::string& p_name) : Agent(p_name) {}

	void setup() override { send_by_name("pong", "ping"); }

	void action(const cam::MessagePointer& p_message) override {
		std::cout << format(p_message) << '\n';
		stop();
	}
};

int main() {
	cam::Environment l_environment({.m_turns = 10, .m_mode = cam::Mode::Sequential});
	l_environment.add<Ping>("ping");
	l_environment.add<Pong>("pong");
	l_environment.start();
	return 0;
}
```

It prints:

```
[ping -> pong]: ping
[pong -> ping]: pong
```

## What it does

| You want to | See |
|---|---|
| write agents that send, receive and look at each other | [examples 01 to 05](Examples/README.md) |
| answer the outside, save the state of an agent | [06-ask](Examples/06-ask/README.md), [07-save-restore](Examples/07-save-restore/README.md) |
| move an agent to another program, with its state | [08-migration](Examples/08-migration/README.md) |
| link programs, on one machine or over Zenoh or MQTT | [09-network](Examples/09-network/README.md), [docs/NETWORK.md](docs/NETWORK.md) |
| look at a running system, pause it, act on it | [10-admin](Examples/10-admin/README.md), [the tools](tools/README.md) |
| join a REST or MQTT bus | [11-adapter](Examples/11-adapter/README.md), [docs/ADAPTERS.md](docs/ADAPTERS.md) |
| place agents on a grid, in a plane, or in a space of yours | [13-game-of-life](Examples/13-game-of-life/README.md), [18-flock](Examples/18-flock/README.md), [docs/SPACES.md](docs/SPACES.md) |
| let agents share a value, or see only those they know | [20-market](Examples/20-market/README.md), [19-rumour](Examples/19-rumour/README.md) |
| bring a program written with ActressMAS in C# | [docs/FROM_CSHARP.md](docs/FROM_CSHARP.md), then [what is new](docs/CONCEPTS.md) |
| see whole models, most of them in a window | [examples 12 to 21](Examples/README.md) |

**[API.md](API.md) is the public API on one page**: what you want to do and what to write, then every class and function.
[The reference](https://jferdelyi.github.io/CPPActressMAS/) gives each one its parameters and a usage.

## Watch it run

The tools, in Rust, join a running system without a line of code. `cam` is a command line, `cam-console` the window
above. `cam-wanderers` draws the agents of an example, and moves them by drag and drop:

![The window of the wanderers example: four environments, their agents as dots, and one dragged to another environment](docs/images/wanderers.png)

``` bash
cargo build --release --manifest-path tools/Cargo.toml   # Rust 1.100 or later
tools/target/release/cam env list
```

## Where it stands

- **Platforms.** macOS, Linux and Windows are built and tested at every change. The iOS and Android libraries are
  built, never run. The MQTT and Zenoh transports are not tested under Windows.
- **Speed.** ×2.2 to ×9.6 faster than the C# on eight benchmarks, measured in December 2026 on the same machine:
  [docs/PERFORMANCE.md](docs/PERFORMANCE.md).
- **With ActressMAS in C#.** Agents in C++ and in C# exchange messages through its unchanged server; they do not move from
  one to the other: [the table](docs/NETWORK.md#with-a-system-in-c).
- **Security.** Nothing leaves the machine by default. Over a network, [certificates](docs/CERTIFICATES.md) encrypt it and
  choose who joins: [SECURITY.md](SECURITY.md).

## The repository

| Folder | What it holds |
|---|---|
| [`include/`](include/CPPActressMAS/README.md), [`src/`](src/CPPActressMAS/README.md) | the core: its public headers, its sources |
| [`transports/`](transports/README.md) | the network transports and the adapters, each a library of its own |
| [`allocator/`](allocator/README.md) | a faster allocator, for the programs that want it |
| [`Examples/`](Examples/README.md) | 21 examples, in the order they are read |
| [`tools/`](tools/README.md) | the command line, the console and the protocol, in Rust |
| [`tests/`](tests/README.md) | the tests of the core, and how to run them all |
| [`docs/`](docs/README.md) | the guides |

To change something: [CONTRIBUTING.md](CONTRIBUTING.md). What is new: [CHANGELOG.md](CHANGELOG.md).

## Licence

Eclipse Public License 2.0 ([LICENSE](LICENSE)). The ActressMAS repository is under the Apache License 2.0, while many of
its C# files carry a GNU GPL notice: [docs/DEPENDENCIES.md](docs/DEPENDENCIES.md) says what comes from where, with the
licence of each dependency.
