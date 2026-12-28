# 16 · fire patrol: beliefs, desires, intentions

A patrol walks along a terrain and puts out the fires it meets, with water taken from the left end. It is a BDI agent:
what it does comes from what it has in mind, one step after the other, at each turn:

1. **beliefs** (`revise_beliefs`): where it is, whether it carries water, where it saw a fire;
2. **desires** (`weigh_desires`): to patrol, always; to put out the fire, when it believes there is one;
3. **intention** (`choose_intention`): the one desire it commits to; a fire comes before the patrol;
4. **plan** (`make_plan`): the actions that fulfil the intention, such as go to the water, fill, go to the fire, pour;
5. **action** (`act`): the next one of the plan.

The patrol makes a plan only when its intention changes or its plan is done: it does not think again at each step. A
fire seen on the way becomes a belief, and its turn comes once the first one is out.

- **The terrain** (`FirePatrol.hpp`) is a grid of one row, whose ground is grass, water or fire. The patrol sees its cell and
  the two beside it, and shows what it has in mind.
- **The weather** is an agent that stands nowhere: it lights a fire when asked, on grass only.
- **The window** (`main.cpp`) draws the terrain and the mind of the patrol. A click lights a fire: the window makes
  the request `fire`, which the weather answers, and goes on drawing while it waits.

## Run it

``` bash
cmake --preset debug
cmake --build --preset debug --target FirePatrol
build/debug/Examples/FirePatrol
```

The window needs raylib, as [`13-game-of-life`](../13-game-of-life/README.md).

## What you see

A terrain of 20 cells, the water in blue at the left end, a fire as an orange triangle, the patrol as a disk above its
cell. Press Play: it walks to the right until it sees the fire. Its intention changes, it goes back for water (its disk
turns blue inside), returns and pours. Click on the terrain to light other fires, and read under it what the patrol
believes, wants and plans. In pause, a fire is lit at the next turn.

## What it uses

| Function | Header | Role here |
|---|---|---|
| `Agent::default_action()` | `CPPActressMAS/Agent.h` | The whole cycle, at a turn without a message |
| `Grid::ground(cell)`, `change_ground()` | `CPPActressMAS/Grid.h` | What the patrol sees; the water poured; the fire lit |
| `Situated::show(mind)` | `CPPActressMAS/Grid.h` | What the window reads of the patrol, with `Grid::picture()` |
| `Environment::space<Terrain>()` | `CPPActressMAS/Environment.h` | How the weather, which has no cell, reaches the terrain |
| `Environment::answer_by()`, `ask()` | `CPPActressMAS/Environment.h` | The window makes the request `fire`; the weather answers it |
| `Message::sender()` | `CPPActressMAS/Message.h` | Who the weather answers: here, the world outside |

Its test, `examples.FirePatrol` ([`tests/examples/fire_patrol.cpp`](../tests/examples/fire_patrol.cpp)), runs the patrol
without the window: the fires it puts out, two side by side among them, its plan action by action, and the fires lit
from outside. The BDI agent of the C# (E02) keeps its own comparisons, `iso.BDI` and `iso.BDIAdjacent`.
