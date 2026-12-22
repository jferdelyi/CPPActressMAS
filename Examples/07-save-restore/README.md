# 07 · save-restore: saving the state of an agent and taking it back

An agent says which of its fields make its state: `save_state` gives them as a JSON value, `load_state` takes them
back. The counter counts three turns, saves its state and sends it to the archive before it stops. The archive builds
a new counter, gives it the saved state and adds it to the environment: the new counter, with a new id, goes on from
three to six.

The same two functions carry an agent from one environment to another (`08-migration`).

## Run it

``` bash
cmake --preset debug
cmake --build --preset debug --target SaveRestore
build/debug/Examples/SaveRestore
```

## What you see

```
counter: 1
counter: 2
counter: 3
counter: saved {"count":3}
archive: restored {"count":3}
counter: 4
counter: 5
counter: 6
```

## What it uses

| Function | Header | Role here |
|---|---|---|
| `Agent::save_state()` | `CPPActressMAS/Agent.h` | The state of the counter, as a JSON value |
| `Agent::load_state(state)` | `CPPActressMAS/Agent.h` | The new counter takes the saved state back |
| `Environment::add(agent)` | `CPPActressMAS/Environment.h` | Adds an agent built by the caller; it runs from the next turn |
| `Agent::send_by_name(name, json)` | `CPPActressMAS/Agent.h` | The state travels to the archive in a message |

Its test, `examples.SaveRestore.approval`, compares its output with
[`tests/examples/expected/SaveRestore.txt`](../tests/examples/expected/SaveRestore.txt).
