# 01 · hello: one agent in an environment

The smallest program with CAM. An agent is a class derived from `cam::Agent`; the environment runs it turn after
turn. The agent greets once, counts three turns, then stops itself; an environment with no agent left ends.

## Run it

``` bash
cmake --preset debug
cmake --build --preset debug --target Hello
build/debug/Examples/Hello
```

## What you see

```
Hello, I am greeter
greeter: turn 1
greeter: turn 2
greeter: turn 3
greeter: goodbye
```

## What it uses

| Function | Header | Role here |
|---|---|---|
| `cam::Environment` | `CPPActressMAS/Environment.h` | The environment, with its defaults: no limit of turns, the agents of a turn run in parallel |
| `Environment::add<T>(...)` | `CPPActressMAS/Environment.h` | Creates the agent from the arguments of its constructor |
| `Environment::start()` | `CPPActressMAS/Environment.h` | Runs the turns; returns when no agent is left |
| `Agent::setup()` | `CPPActressMAS/Agent.h` | Called once, before the first turn of the agent |
| `Agent::default_action()` | `CPPActressMAS/Agent.h` | Called at a turn that brought nothing, here at each one |
| `Agent::stop()` | `CPPActressMAS/Agent.h` | Removes the agent at the end of its turn |
| `Agent::name()` | `CPPActressMAS/Agent.h` | The name given to `add` |

Its test, `examples.Hello.approval`, compares its output with
[`tests/examples/expected/Hello.txt`](../tests/examples/expected/Hello.txt).
