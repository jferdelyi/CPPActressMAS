# 05 · observables: seeing the others without a message

An agent shows what it wants to the others, any type of the program, and the others watch whoever shows that type,
without any message. The lighthouse shows its light, `on`, `off`, `on`, one turn each, then stops. The ships say once, in
their `setup()`, that they watch the lights: they are told of each one, and when the lighthouse is gone, they stop.

This example runs its agents one after the other (`Sequential`), in the order they were added: each ship hears at once of
what the lighthouse has just shown. In `Parallel`, it hears of it in the next turn. Shown twice before its turn, only the
last view is told: a view is a state, not an event.

**Watch or look?** An agent that waits for a change watches. An agent that needs all the others at each turn, changed or
not, looks at them in a loop: the cells of the game of life ([13-game-of-life](../13-game-of-life/README.md)) count their
neighbours that way.

## Run it

``` bash
cmake --preset debug
cmake --build --preset debug --target Observables
build/debug/Examples/Observables
```

## What you see

```
ship-1 sees the light on
ship-2 sees the light on
ship-1 sees the light off
ship-2 sees the light off
ship-1 sees the light on
ship-2 sees the light on
ship-1: the light is gone
ship-2: the light is gone
```

## What it uses

| Function | Header | Role here |
|---|---|---|
| `Agent::show(view)` | `CPPActressMAS/Agent.h` | The lighthouse shows its light, in place of the last one |
| `Agent::watch<View>(then)` | `CPPActressMAS/Agent.h` | A ship is told when a light changes, or is gone |
| `Change` | `CPPActressMAS/Look.h` | What it is told: the view, null once gone, the id and the name of the agent |
| `EnvironmentConfig::m_mode` | `CPPActressMAS/EnvironmentConfig.h` | `Sequential`: one agent after the other |

Its test, `examples.Observables.approval`, compares its output with
[`tests/examples/expected/Observables.txt`](../tests/examples/expected/Observables.txt).
