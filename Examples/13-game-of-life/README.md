# 13 · game-of-life: a window in the program

Conway's game of life, one agent per cell, drawn in a window of the same program. The environment runs on its own
thread; the window draws the board and drives the environment.

- **The cells** (`GameOfLife.hpp`): the board is a grid, with an agent in each cell. A cell shows whether it lives, and
  looks at the eight around it, without any message. All the cells of a turn run at once, and each sees the board as it
  was when the turn began: a turn is a generation.
- **The window** (`main.cpp`): raylib draws the board, raygui the buttons. **Play** and **Pause** run or hold the turns
  of the environment, **Step** runs one generation. The buttons and the colours are those of every example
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
generation every 100 ms or so; Step shows the next one.

## What it uses

| Function | Header | Role here |
|---|---|---|
| `Environment::create_space<Board>()` | `CPPActressMAS/Environment.h` | The board, a `Grid` of 30 by 30 cells |
| `Grid::add<T>(cell)` | `CPPActressMAS/Grid.h` | An agent in each cell |
| `Situated::show(view)` | `CPPActressMAS/Grid.h` | What the other cells see of this one: whether it lives |
| `Situated::look(1)` | `CPPActressMAS/Grid.h` | The eight cells around |
| `Grid::picture()` | `CPPActressMAS/Grid.h` | What the window draws, while the simulation runs |
| `Agent::default_action()` | `CPPActressMAS/Agent.h` | Called at a turn that brought nothing, here at each one |
| `EnvironmentConfig::m_delay_after_turn` | `CPPActressMAS/EnvironmentConfig.h` | The pause after each turn, in milliseconds |
| `Environment::step()` | `CPPActressMAS/Environment.h` | Runs some turns, then holds; before `start()`, the first turns |
| `Environment::pause()`, `resume()`, `is_paused()` | `CPPActressMAS/Environment.h` | Hold and run again the turns, from the thread of the window |
| `Environment::start_in_background()` | `CPPActressMAS/Environment.h` | Runs the simulation on a thread of its own; the `Run` it gives ends it when the window closes |

Its test, `examples.GameOfLife` ([`tests/examples/game_of_life.cpp`](../tests/examples/game_of_life.cpp)), runs the
cells without the window: a blinker and a glider after a few generations, many times over, as the threads never take the
cells in the same order.
