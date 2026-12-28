# 15 · explorers: reactive agents

Explorers bring the samples of a planet back to their base. None of them has a plan, a map nor a memory: an explorer
reacts to what it perceives, by five rules. The first that fits wins:

1. an obstacle ahead: walk somewhere else;
2. a sample aboard, at the base: drop it;
3. a sample aboard, elsewhere: go one cell closer to the base;
4. a sample on the ground: take it;
5. otherwise: walk at random.

- **An explorer** (`Explorers.hpp`) perceives its cell, its ground and whether the way is free, no more. It does one thing
  per turn: a step, a sample taken, or one dropped.
- **The planet** is a class derived from `cam::Environment`. Its map is a grid: the ground of a cell holds the samples left
  there. It stops the simulation once every sample is at the base.
- **The window** (`main.cpp`) draws the map; **Play**, **Pause** and **Step** drive the environment.

The explorers act at once, on several threads. The grid gives a cell to one of them only, and changes a ground for one at a
time, so two explorers never take the same cell nor the same sample; the base is a shared cell, with room for all.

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
| `Environment::share(value)`, `Agent::shared<T>()` | `CPPActressMAS/Environment.h` | The place of the base, that every agent of the environment may read |
| `Agent::default_action()` | `CPPActressMAS/Agent.h` | The rules, at each turn: nobody writes to an explorer |
| `Situated::move_to(cell)` | `CPPActressMAS/Grid.h` | A step; false on an obstacle |
| `Grid::ground(cell)`, `change_ground()` | `CPPActressMAS/Grid.h` | The samples of a cell, seen, taken, dropped |
| `Grid::allow_many(cell)` | `CPPActressMAS/Grid.h` | The base, where several explorers may stand |
| `Environment::turn_finished()`, `stop()` | `CPPActressMAS/Environment.h` | The planet ends the simulation once every sample is home |

Its test, `examples.Explorers` ([`tests/examples/explorers.cpp`](../tests/examples/explorers.cpp)), runs the explorers
without the window: every sample reaches the base, two explorers never share a cell elsewhere, and the rules win in
their order. The reactive agents of the C# (E01) keep their own comparison, `iso.Reactive`.
