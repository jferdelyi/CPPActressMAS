# 15 · explorers: reactive agents

Explorers bring the samples of a planet back to their base. None of them has a plan, a map nor a memory: an explorer
reacts to what it perceives, by five rules. The first that fits wins:

1. an obstacle ahead: walk somewhere else;
2. a sample aboard, at the base: drop it;
3. a sample aboard, elsewhere: go one cell closer to the base;
4. a sample on the ground: take it;
5. otherwise: walk at random.

- **An explorer** (`Explorers.hpp`) asks the planet for one action at a time: `go`, `take` or `drop`.
- **The planet** is an agent too, the only one that knows the map. It does what it is asked, then answers with what the
  explorer perceives from there: its place, whether the way was blocked, a sample aboard, a sample on the ground. It
  stops the simulation once every sample is at the base.
- **The window** (`main.cpp`) draws the map; **Play**, **Pause** and **Step** drive the environment.

The explorers act at once, on several threads. The planet handles their messages one after the other, so two explorers
never take the same cell nor the same sample; at the base, there is room for all of them.

## Run it

``` bash
cmake --preset debug
cmake --build --preset debug --target Explorers
build/debug/Examples/Explorers
```

The window needs raylib, as [`13-game-of-life`](../13-game-of-life/README.md).

## What you see

A map of 21 by 21 cells, its base in blue in the middle, thirty samples as small orange squares, six explorers as
disks. Press Play: they wander; one that finds a sample turns orange inside and walks straight home, around the others.
The count at the bottom goes up to 30 of 30, then the simulation ends.

## What it uses

| Function | Header | Role here |
|---|---|---|
| `Environment::set_global_data()`, `get_global_data(key)` | `CPPActressMAS/Environment.h` | The place of the base, that every agent of the environment may read |
| `Agent::send_by_name()` | `CPPActressMAS/Agent.h` | An explorer asks the planet |
| `Agent::send()` | `CPPActressMAS/Agent.h` | The planet answers the explorer |
| `Agent::action()` | `CPPActressMAS/Agent.h` | The rules, at each answer |
| `Environment::stop()` | `CPPActressMAS/Environment.h` | Asked by the planet: the simulation ends with the turn |

Its test, `examples.Explorers` ([`tests/examples/explorers.cpp`](../tests/examples/explorers.cpp)), runs the explorers
without the window: every sample reaches the base, two explorers never share a cell elsewhere, and the rules win in
their order. The reactive agents of the C# (E01) keep their own comparison, `iso.Reactive`.
