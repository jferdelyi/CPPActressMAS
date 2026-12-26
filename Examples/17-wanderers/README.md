# 17 · wanderers: a window joined from outside

Two programs. `Wanderers` runs agents that walk, in four environments, and draws nothing. `cam-wanderers` is a window that
joins it from outside: it draws the agents where they are, and moves them from one environment to another by drag and
drop.

The window runs no agent and knows nothing of the code of the first program. It reads and acts through the
administration channel ([docs/ADMIN.md](../../docs/ADMIN.md)), as the console does.

- **A wanderer** (`Wanderer.hpp`) walks in its square, a step per turn, and bounces on the sides. It shows its
  position, which the window reads. Its state travels with it: a moved wanderer goes on from the same place.
- **The zones** (`Zones.hpp`) are the environments, `zone-1` to `zone-4`, each on its thread. Open the walls, and the
  wanderers go from one to the next by themselves.
- **The window** ([`cam-wanderers/`](cam-wanderers/README.md)), in Rust, draws the zones as squares and the wanderers as
  dots.

![The window: four zones, their wanderers as dots, and one dragged to another zone](../../docs/images/wanderers.png)

## Run it

In a first terminal, the agents. The program says `ready`, runs until you press Ctrl-D (under Windows, Ctrl-Z then
Enter), then prints how many wanderers each zone holds:

``` bash
cmake --preset core
cmake --build --preset core --target Wanderers
build/core/Examples/Wanderers
```

In a second one, the window, with Rust 1.100 or later (`--lang fr` for French):

``` bash
cargo run --release --manifest-path tools/Cargo.toml -p cam-wanderers
```

## What you see

Four squares and twelve dots that walk.

1. Leave the pointer on a dot: it stops. Take it away: it walks on.
2. Drag it to another zone and drop it: the agent moved to another environment, and goes on from there.
3. Tick "Open the walls": the wanderers cross the inner sides by themselves, and the counts of the zones move.

The window also adds and removes wanderers and zones, and saves the whole scene to a file:
[its guide](cam-wanderers/README.md).

## What it uses

| Function | Header | Role here |
|---|---|---|
| `Environment::register_agent_type()` | `CPPActressMAS/Environment.h` | The type a tool may add, and that a moved agent is rebuilt from |
| `Environment::set_environment_factory()` | `CPPActressMAS/Environment.h` | The window asks for a zone, the program creates it |
| `Agent::show(view)` | `CPPActressMAS/Agent.h` | Its position and its walls, as the window reads them |
| `Environment::share()`, `change<T>()`, `Agent::shared<T>()` | `CPPActressMAS/Environment.h` | Which zones are beside a zone |
| `Agent::move()` | `CPPActressMAS/Agent.h` | A wanderer goes through an open side |
| `Agent::move_failed(error)` | `CPPActressMAS/Agent.h` | The side was a wall after all: it turns back |
| `Agent::random()` | `CPPActressMAS/Agent.h` | Where it begins, and how it turns |
| `Agent::save_state()`, `load_state()` | `CPPActressMAS/Agent.h` | What travels with it, and what a file keeps |

`Wanderers [--turns N] [--scenario <file>] [namespace [zenoh <port>]]` also starts from a saved scene, such as
`three-zones.json`, or listens on Zenoh.

Its tests are `examples.Wanderers`, and `rust.cam` for the window against this program.
