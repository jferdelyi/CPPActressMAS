# 05 · observables: seeing the others without a message

An agent can show properties of its own, its observables, and an agent built to observe sees those of the others,
without any message. The lighthouse writes its light, `on`, `off`, `on`, one turn each, then stops. The ships keep,
through their perception filter, whoever has a light, and say what they see; once the lighthouse is gone, they see
nothing more and stop.

An agent publishes its observables at the end of each of its turns. This example runs its agents one after the other
(`Sequential`), in the order they were added, so that each ship looks once the lighthouse has written. In parallel, a
ship could look before or after the lighthouse writes in the same turn: the game of life (`13-game-of-life`) shows how
agents in parallel look in one turn and change in the next.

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
| `Agent::m_observables` | `CPPActressMAS/Agent.h` | The lighthouse writes its light there |
| `Agent(name, true)` | `CPPActressMAS/Agent.h` | `true`: the ship observes the others |
| `Agent::perception_filter(observed)` | `CPPActressMAS/Agent.h` | Which of the others the ship sees: whoever has a light |
| `Agent::see(observed)` | `CPPActressMAS/Agent.h` | Called before the action of the ship, with what its filter kept |
| `EnvironmentConfig::m_mode` | `CPPActressMAS/EnvironmentConfig.h` | `Sequential`: one agent after the other |

Its test, `examples.Observables.approval`, compares its output with
[`tests/examples/expected/Observables.txt`](../tests/examples/expected/Observables.txt).
