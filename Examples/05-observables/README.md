# 05 · observables: seeing the others without a message

An agent shows what it wants to the others, any type of the program, and the others look at whoever shows that type,
without any message. The lighthouse shows its light, `on`, `off`, `on`, one turn each, then stops. The ships look for a
light and say what they see; once the lighthouse is gone, they see nothing more and stop.

This example runs its agents one after the other (`Sequential`), in the order they were added: each ship sees at once
what the lighthouse has just shown. In `Parallel`, every agent of a turn sees the others as they were when the turn
began: the game of life ([13-game-of-life](../13-game-of-life/README.md)) relies on it. Shown twice in such a turn, only the
last view is seen: a view is a state, not an event.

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
| `Agent::look<View>()` | `CPPActressMAS/Agent.h` | The agents that show a light, to go through in a loop |
| `Look`, `Seen` | `CPPActressMAS/Look.h` | What `look` gives: for each agent, its view, its id and its name |
| `EnvironmentConfig::m_mode` | `CPPActressMAS/EnvironmentConfig.h` | `Sequential`: one agent after the other |

Its test, `examples.Observables.approval`, compares its output with
[`tests/examples/expected/Observables.txt`](../tests/examples/expected/Observables.txt).
