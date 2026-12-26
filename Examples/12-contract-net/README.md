# 12 · contract net: an interaction protocol

Agents that work together often follow a protocol: a known sequence of messages, each with its intent. In the
contract net, a manager calls for proposals on a task (`cfp`). Each contractor proposes a price (`propose`) or refuses
(`refuse`). Once every contractor has answered, the manager accepts the cheapest proposal (`accept-proposal`) and rejects
the others (`reject-proposal`). The winner does the task and informs the manager (`inform`).

The performative of each message travels in its JSON content, with the rest of the message: the price of a proposal,
the result of the task. The manager asks every contractor at once, those whose name holds `contractor-`, and gets their
answers together: when the last one comes, or after five turns if one stays silent. Then it asks the winner alone, and
waits for its report the same way.

The environment runs in parallel: the contractors answer in the same turn, from several threads. Only the manager
prints, once it holds every answer, so the output does not depend on their order.

## Run it

``` bash
cmake --preset debug
cmake --build --preset debug --target ContractNet
build/debug/Examples/ContractNet
```

## What you see

```
cfp: carry 12 t to the port
contractor-a proposes 120
contractor-b refuses
contractor-c proposes 95
reject contractor-a
accept contractor-c
contractor-c: done
```

## What it uses

| Function | Header | Role here |
|---|---|---|
| `ask(ids, content, turns, then)` | `CPPActressMAS/Agent.h` | The call for proposals to every contractor, and the acceptance to the winner; `then` receives the replies |
| `get_filtered_agents(fragment)` | `CPPActressMAS/Agent.h` | Who the contractors are |
| `send(id, content)` | `CPPActressMAS/Agent.h` | The answers, the rejections, the report |
| `Message::get_sender()`, `Message::get_sender_name()` | `CPPActressMAS/Message.h` | Who answered, to answer them back |
| `Message::as_json()` | `CPPActressMAS/Message.h` | The performative and the rest of the message |
| `EnvironmentMasMode::Parallel` | `CPPActressMAS/EnvironmentConfig.h` | The contractors act in the same turn, on several threads |

Its test, `examples.ContractNet.approval`, compares its output with
[`tests/examples/expected/ContractNet.txt`](../tests/examples/expected/ContractNet.txt). The contract net of the C#
(E08) keeps its own comparison, `iso.ContractNet`.
