# 02 · messages: two agents write to each other

Agents talk by messages. Alice sends `ping 1` to Bob by its name; Bob answers whoever wrote to him, by the id of the
sender, with `pong`. Three rounds, then Alice says `goodbye` and both stop.

The receiver reads each message in `action`, one call per message. The agents of a turn run in parallel; here they
print one at a time, each when the other has written to it.

## Run it

``` bash
cmake --preset debug
cmake --build --preset debug --target Messages
build/debug/Examples/Messages
```

## What you see

```
bob: ping 1 from alice
alice: pong from bob
bob: ping 2 from alice
alice: pong from bob
bob: ping 3 from alice
alice: pong from bob
bob: goodbye from alice
```

## What it uses

| Function | Header | Role here |
|---|---|---|
| `Agent::send_by_name(name, text)` | `CPPActressMAS/Agent.h` | Alice writes to the first agent named `bob` |
| `Agent::send(id, text)` | `CPPActressMAS/Agent.h` | Bob answers the sender of the message, by its id |
| `Agent::action(message)` | `CPPActressMAS/Agent.h` | Called once for each message received |
| `Message::as_text()` | `CPPActressMAS/Message.h` | The content of a text message |
| `Message::get_sender()`, `Message::get_sender_name()` | `CPPActressMAS/Message.h` | Who wrote the message: its id, its name |

Its test, `examples.Messages.approval`, compares its output with
[`tests/examples/expected/Messages.txt`](../tests/examples/expected/Messages.txt).
