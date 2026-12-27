# 06 · ask: the world outside asks, an agent answers

Code outside the agents (a web service, a window, `main` here) can ask an agent a question and wait for its reply.
The question leaves with a reply address of its own as sender; the agent answers it as it answers anyone, by
`send(p_message->sender(), ...)`. A question the agent leaves unanswered ends at its deadline; a name that no agent
has is told at once.

The environment runs on its own thread, without a turn limit, and keeps running with no agent left
(`m_stop_if_empty = false`); the main thread ends it with `stop()`. An agent must not ask this way during its turn: it
would hold the simulation while it waits. It has an `ask` of its own ([12-contract-net](../12-contract-net/README.md)).

## Run it

``` bash
cmake --preset debug
cmake --build --preset debug --target Ask
build/debug/Examples/Ask
```

## What you see

```
reading? reply "21.5 degrees"
colour? no reply in time
reading? to a sensor that is not there: nobody of that name
```

## What it uses

| Function | Header | Role here |
|---|---|---|
| `Environment::ask_by_name(name, content, timeout)` | `CPPActressMAS/Environment.h` | Asks the first agent of that name; a `std::future` of the reply |
| `Result`, `ErrorCode::Timeout`, `ErrorCode::UnknownDestination` | `CPPActressMAS/Result.h` | The reply, or why there is none |
| `EnvironmentConfig::m_stop_if_empty` | `CPPActressMAS/EnvironmentConfig.h` | Keeps the environment running until `stop()` |
| `Environment::start_in_background()`, `Environment::stop()` | `CPPActressMAS/Environment.h` | The turns on their own thread, ended from `main` |

Its test, `examples.Ask.approval`, compares its output with
[`tests/examples/expected/Ask.txt`](../tests/examples/expected/Ask.txt).
