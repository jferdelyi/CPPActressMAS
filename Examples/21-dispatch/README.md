# 21 · dispatch: orders in words

A dispatcher sends one line of text per order, such as `carry parcel-7 harbour`. The courier that receives it splits the
line into an action and its parameters, does it, and answers. Each order is a conversation of its own, so the
dispatcher knows which one an answer is about. One order makes no sense: the courier says so.

After five turns the simulation stops, with its agents still there. The program looks at them, sends a note to a
courier drawn at random, and lets two more turns run.

## Run it

``` bash
cmake --preset debug
cmake --build --preset debug --target Dispatch
build/debug/Examples/Dispatch
```

## What you see

```
[dispatcher -> ann]: carry parcel-7 harbour
[dispatcher -> ben]: carry parcel-8 station
[dispatcher -> ben]: fly
ben does not know how to fly
order 1: parcel-7 is at the harbour
order 2: parcel-8 is at the station
-- 3 agents, seed 3
-- a note for ann
[dispatcher -> ann]: note the bridge is closed
ann notes: the bridge is closed
```

The same at each run: the seed is given.

## What it uses

| Function | Header | Role here |
|---|---|---|
| `format(message)` | `CPPActressMAS/Agent.h` | The line of a log: from whom, to whom, what |
| `Message::parse()` | `CPPActressMAS/Message.h` | The first word, then the others in a list |
| `Message::parse_rest()` | `CPPActressMAS/Message.h` | The first word, then the others as one text |
| `SendOptions::m_conversation_id` | `CPPActressMAS/Network.h` | Puts a message in a conversation |
| `Message::conversation_id()` | `CPPActressMAS/Message.h` | The conversation of a message received |
| `random_agent()`, `agent_name(id)` | `CPPActressMAS/Environment.h` | An agent drawn with the seed, and its name |
| `continue_simulation(turns)` | `CPPActressMAS/Environment.h` | More turns, with the same agents |

**Words or a type?** Words are quick to write and to read in a log, and an agent in C# understands them. For more than a
few parameters, send a type of yours: [04-objects](../04-objects/README.md). To wait for all the answers to a question,
use `ask`: [12-contract-net](../12-contract-net/README.md).

Its test, `examples.Dispatch.approval`, compares its output with
[`tests/examples/expected/Dispatch.txt`](../tests/examples/expected/Dispatch.txt).
