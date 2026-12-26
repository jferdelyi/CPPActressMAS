# 14 · predator and prey: agents are born and die

Prey and predators share a grid, one agent each. The population is not fixed: agents are added and removed while the
simulation runs, and nobody decides how many there will be.

- **A prey** walks into an empty cell beside it. Every three turns, it has a young in an empty cell beside it.
- **A predator** eats a prey beside it and takes its cell; it walks when there is none, and starves after three turns
  without eating. Every eight turns, it has a young.
- **The world** (`PredatorPrey.hpp`) is a class derived from `cam::Environment`: it makes the grid, which gives a cell to
  one animal only, and counts both populations at the end of each turn.
- **The window** (`main.cpp`) draws the grid and the curve of both populations; **Play**, **Pause** and **Step** drive
  the world.

The agents of a turn act one after the other, in a random order: two of them never take the same cell, and a prey
eaten before its turn does not act any more.

## Run it

``` bash
cmake --preset debug
cmake --build --preset debug --target PredatorPrey
build/debug/Examples/PredatorPrey
```

The window needs raylib, as [`13-game-of-life`](../13-game-of-life/README.md).

## What you see

A grid of 40 by 40 cells: the prey are blue disks, the predators orange squares. Press Play: the prey fill the grid,
the predators follow, eat more than is born and starve, and it begins again. Under the grid, the two curves go up and
down, the predators a little after the prey. The run is the same each time (its seed is fixed).

## What it uses

| Function | Header | Role here |
|---|---|---|
| `Grid::free_beside(cell)`, `Random::pick(cells)` | `CPPActressMAS/Grid.h`, `Random.h` | A free cell beside, drawn at random |
| `Situated::move_to(cell)` | `CPPActressMAS/Grid.h` | A step |
| `Grid::add<T>(cell)` | `CPPActressMAS/Grid.h` | A birth, during a turn: the young acts from the next one |
| `Situated::take_over(cell)` | `CPPActressMAS/Grid.h` | A prey eaten: it leaves, and the predator has its cell |
| `Agent::stop()` | `CPPActressMAS/Agent.h` | A predator that starves: it ends by itself |
| `Environment::turn_finished()` | `CPPActressMAS/Environment.h` | Overridden to count the populations at the end of each turn |
| `Environment::share()`, `change()`, `shared()` | `CPPActressMAS/Environment.h` | Both populations over time, that the window reads |
| `EnvironmentMasMode::SequentialRandom` | `CPPActressMAS/EnvironmentConfig.h` | One agent at a time, in a random order |
| `EnvironmentConfig::m_seed` | `CPPActressMAS/EnvironmentConfig.h` | The same order at each run |
| `EnvironmentConfig::m_stop_if_empty` | `CPPActressMAS/EnvironmentConfig.h` | False: the world waits, even once everyone is dead |

Its test, `examples.PredatorPrey` ([`tests/examples/predator_prey.cpp`](../tests/examples/predator_prey.cpp)), runs the
world without the window: who eats, who starves, where the young are born, and a grid that always holds the living
agents. The predator and prey of the C# (E11) keep their own comparisons, `iso.PredatorPrey` and `iso.PredatorPreyGui`.
