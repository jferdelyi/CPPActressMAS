# 04 · objects: a type of your own in a message

A message can carry a type of your own as a JSON value. `to_json` and `from_json`, beside the type, say how an `Order`
becomes a JSON value and back; nlohmann::json finds them by their argument. Alice sends an order to the shop, the shop
reads it back as an `Order` and answers.

Between the agents of one process, the value is handed over as it is: it is encoded only to leave the process.

## Run it

``` bash
cmake --preset debug
cmake --build --preset debug --target Objects
build/debug/Examples/Objects
```

## What you see

```
shop: alice orders 3 x apple
alice got: ready: 3 x apple
```

## What it uses

| Function | Header | Role here |
|---|---|---|
| `to_json`, `from_json` | your own code, for `cam::json` (nlohmann::json) | How an `Order` becomes a JSON value, and back |
| `Agent::send_by_name(name, json)` | `CPPActressMAS/Agent.h` | Alice sends the order as a JSON value |
| `Message::as_json()` | `CPPActressMAS/Message.h` | The shop reads the value, then `get<Order>()` |
| `Agent::send(id, text)` | `CPPActressMAS/Agent.h` | The shop answers the sender |

Its test, `examples.Objects.approval`, compares its output with
[`tests/examples/expected/Objects.txt`](../tests/examples/expected/Objects.txt).
