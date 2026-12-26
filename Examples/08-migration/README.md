# 08 · migration: an agent leaves for another environment with its state

An agent can move from its environment to another one and take its state with it. Two environments of one process,
`home` and `island`, see each other without any configuration: they meet on the loopback of the process, in memory.
The traveller waits until it may move to the island, then moves there with its souvenirs. On arrival, the island
builds it again from its type, gives it its saved state and runs its `setup` once more. It gets a shell from the
keeper, then sends a postcard to the friend left at home, in the other environment.

What travels is what `save_state` gives (`07-save-restore`). The type travels by its name: `CAM_AGENT_TYPE` gives one
to a type declared in an anonymous namespace, which has none of its own.

## Run it

``` bash
cmake --preset debug
cmake --build --preset debug --target Migration
build/debug/Examples/Migration
```

## What you see

```
traveller: leaving home
traveller: arrived on the island with ["a map"]
keeper: hello from traveller
traveller: now carries ["a map","a shell"]
friend: postcard "greetings from the island"
```

## What it uses

| Function | Header | Role here |
|---|---|---|
| `EndpointConfig::m_name` | `CPPActressMAS/transport/Types.h` | The name each environment announces to the others (`.m_endpoint` of its configuration) |
| `Agent::find_environment(name)` | `CPPActressMAS/Agent.h` | The id of the island, once it is online |
| `Agent::can_move(id)`, `Agent::move(id)` | `CPPActressMAS/Agent.h` | Whether a move there may start, then the move |
| `Agent::move_failed(error)` | `CPPActressMAS/Agent.h` | Told when the move did not take place |
| `Agent::save_state()`, `Agent::load_state(state)` | `CPPActressMAS/Agent.h` | What the traveller carries |
| `Environment::start_in_background()` | `CPPActressMAS/Environment.h` | The island runs on a thread of its own |
| `CAM_AGENT_TYPE(T)` | `CPPActressMAS/AgentTypes.h` | The name under which the type travels |
| `transport::SendOptions::m_scope` | `CPPActressMAS/transport/Types.h` | `Scope::Network`: the postcard reaches the other environment |

Its test, `examples.Migration.approval`, compares its output with
[`tests/examples/expected/Migration.txt`](../tests/examples/expected/Migration.txt).
