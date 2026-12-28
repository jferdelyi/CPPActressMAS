# 06 · ask: the outside asks the system

A building answers two requests, and opens one agent. Whoever asks names the system and what it asks; the rest of the
building stays private.

- **`temperature`** is answered by the environment itself: a function, called between two turns, makes the average of what
  the rooms show.
- **`valve order`** is answered by an agent. The valve asks the boiler room first, then replies when it is ready. That the
  valve answers is the affair of the building: the answer is signed by the building, and the outside never sees the valve.
- **`hall`** is an agent, made public by the building: the outside asks it by its name, and it signs its own answers. An
  agent is private until its environment says otherwise, as a member of a class.

The program that runs the agents asks with `Environment::ask`, another program with `cam::Client::ask`. Both get a
`std::future`. A request left without a reply ends at its deadline; one that nobody declared is refused at once, even when
a private agent has that name.

An agent must not wait for such a future: it would hold the simulation. Agents ask each other with `Agent::ask`, as the
valve does here; [12-contract-net](../12-contract-net/README.md) asks several at once.

## Run it

``` bash
cmake --preset debug
cmake --build --preset debug --target Ask
build/debug/Examples/Ask
```

## What you see

```
valve order, open: open
valve order, sing: no reply in time
temperature: {"average":34.0,"rooms":3}
valve: the system does not answer that
hall: 19.0
```

## What it uses

| Function | Header | Role here |
|---|---|---|
| `Environment::answer(request, function)` | `CPPActressMAS/Environment.h` | The average temperature, from what the rooms show |
| `Environment::answer_by(request, agent)` | `CPPActressMAS/Environment.h` | The valve takes the orders |
| `Environment::make_public(id)` | `CPPActressMAS/Environment.h` | The hall is open to the outside |
| `Environment::ask(request, content, timeout)` | `CPPActressMAS/Environment.h` | The program asks its own system |
| `Client::ask(environment, request, content, timeout)` | `CPPActressMAS/Client.h` | Another program asks it |
| `Agent::ask(id, content, turns, then)` | `CPPActressMAS/Agent.h` | The valve asks the boiler room, without waiting |
| `Environment::look<View>()` | `CPPActressMAS/Environment.h` | What the rooms show |
| `ErrorCode::Timeout`, `ErrorCode::UnknownDestination` | `CPPActressMAS/Result.h` | Why there is no answer |

Its test, `examples.Ask.approval`, compares its output with
[`tests/examples/expected/Ask.txt`](../tests/examples/expected/Ask.txt).
