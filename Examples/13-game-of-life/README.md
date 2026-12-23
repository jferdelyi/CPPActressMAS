# 13 · game-of-life: a window in the program

Conway's game of life, one agent per cell, drawn in a window of the same program. The environment runs on its own
thread; the window draws the board and drives the environment.

- **The cells** (`GameOfLife.hpp`): a cell has observables, its position and whether it lives. It sees the eight cells
  around it through their observables, without any message: its perception filter keeps them, `see` counts the living
  ones. It looks in one turn and changes in the next, so that no cell changes while the others look.
- **The window** (`main.cpp`): raylib draws the board, raygui the buttons. **Play** and **Pause** run or hold the turns
  of the environment, **Step** runs one generation (two turns). The buttons and the colours are those of every example
  with a window ([`window/Window.hpp`](../window/Window.hpp)).

## Run it

``` bash
cmake --preset debug
cmake --build --preset debug --target GameOfLife
build/debug/Examples/GameOfLife
```

The window needs raylib, which the build fetches (`CAM_EXAMPLES_GUI`, on by default; under Linux, the development
packages of X11 and OpenGL). `-DCAM_EXAMPLES_GUI=OFF` builds the examples without it.

## What you see

A board of 30 by 30 cells, one in three living at first (orange), the same at each run. Play lets it evolve, a
generation every 200 ms or so in the debug build (two turns, each with its pause of 50 ms); Step shows the next
generation.

## What it uses

| Function | Header | Role here |
|---|---|---|
| `Agent(name, true)` | `CPPActressMAS/Agent.h` | An agent with observables |
| `Agent::m_observables` | `CPPActressMAS/Agent.h` | What the other agents see of this one: `x`, `y`, `living` |
| `Agent::perception_filter()` | `CPPActressMAS/Agent.h` | Which agents it sees: the eight cells around |
| `Agent::see()` | `CPPActressMAS/Agent.h` | Called at each turn with the observables it sees |
| `Agent::default_action()` | `CPPActressMAS/Agent.h` | Called at each turn in which no message came |
| `EnvironmentConfig::m_delay_after_turn` | `CPPActressMAS/Environment.h` | The pause after each turn, in milliseconds |
| `Environment::step()` | `CPPActressMAS/Environment.h` | Runs some turns, then holds; before `start()`, the first turns |
| `Environment::pause()`, `resume()`, `is_paused()` | `CPPActressMAS/Environment.h` | Hold and run again the turns, from the thread of the window |
| `Environment::start()`, `stop()` | `CPPActressMAS/Environment.h` | Runs the simulation on its thread; ends it when the window closes |

Its test, `examples.GameOfLife` ([`tests/examples/game_of_life.cpp`](../tests/examples/game_of_life.cpp)), runs the
cells without the window: a blinker and a glider after a few generations, whatever the order in which the cells of a
turn run.
