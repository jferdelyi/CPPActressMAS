# 16 · fire patrol: beliefs, desires, intentions

A patrol walks along a terrain and puts out the fires it meets, with water taken from the left end. It is a BDI agent:
what it does comes from what it has in mind, one step after the other, at each perception:

1. **beliefs** (`revise_beliefs`): where it is, whether it carries water, where it saw a fire;
2. **desires** (`weigh_desires`): to patrol, always; to put out the fire, when it believes there is one;
3. **intention** (`choose_intention`): the one desire it commits to; a fire comes before the patrol;
4. **plan** (`make_plan`): the actions that fulfil the intention, such as go to the water, fill, go to the fire, pour;
5. **action** (`act`): the next one of the plan.

The patrol makes a plan only when its intention changes or its plan is done: it does not think again at each step. A
fire seen on the way becomes a belief, and its turn comes once the first one is out.

- **The terrain** (`FirePatrol.hpp`) is an agent too: it does the actions, and answers with what the patrol sees, its
  cell and the two beside it.
- **The window** (`main.cpp`) draws the terrain and the mind of the patrol. A click lights a fire: the window asks the
  terrain from outside the system and goes on drawing while it waits for the reply.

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
| `Agent::action()` | `CPPActressMAS/Agent.h` | The whole cycle, at each perception |
| `Agent::send_by_name()` | `CPPActressMAS/Agent.h` | An action asked of the terrain |
| `Environment::ask_by_name()` | `CPPActressMAS/Environment.h` | The window lights a fire, and gets the answer of the terrain |
| `Message::get_sender()` | `CPPActressMAS/Message.h` | Who to answer: the patrol, or the world outside, in the same way |
| `EnvironmentMasMode::Sequential` | `CPPActressMAS/EnvironmentConfig.h` | The agents in the order in which they were added |

Its test, `examples.FirePatrol` ([`tests/examples/fire_patrol.cpp`](../tests/examples/fire_patrol.cpp)), runs the patrol
without the window: the fires it puts out, two side by side among them, its plan action by action, and the fires lit
from outside. The BDI agent of the C# (E02) keeps its own comparisons, `iso.BDI` and `iso.BDIAdjacent`.
