# 03 · broadcast: to everyone, then to a group

A message can go to every agent at once, or to every agent whose name holds a fragment. The coach tells every player
the time of the training, then tells the red team alone, by the fragment `red-` of their names, to bring the ball. A
player stops at its first turn without a message, once it has heard something.

## Run it

``` bash
cmake --preset debug
cmake --build --preset debug --target Broadcast
build/debug/Examples/Broadcast
```

## What you see

The players run in parallel and print in the same turn, from several threads: `cam::print` keeps their lines whole. The
lines come in a different order from one run to the next. Each red player hears two messages, the blue one a single
message:

```
red-ann heard: training at nine
red-ann heard: bring the ball
blue-cid heard: training at nine
red-ben heard: training at nine
red-ben heard: bring the ball
```

## What it uses

| Function | Header | Role here |
|---|---|---|
| `Agent::broadcast(text)` | `CPPActressMAS/Agent.h` | Sends to every agent of the environment but the sender |
| `Agent::send_by_fragment_name(fragment, text, options)` | `CPPActressMAS/Agent.h` | Sends to the agents whose name holds the fragment; `m_to_all`: all of them, not only the first |
| `cam::print(parts...)` | `CPPActressMAS/Print.h` | One line, whole, whatever the other threads print |
| `Agent::default_action()` | `CPPActressMAS/Agent.h` | A turn that brought nothing: the player stops there |

Its test, `examples.Broadcast.approval`, sorts the lines of its output and compares them with
[`tests/examples/expected/Broadcast.txt`](../tests/examples/expected/Broadcast.txt).
