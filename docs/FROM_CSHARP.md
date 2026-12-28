# Coming from ActressMAS in C#

What you wrote with ActressMAS v3.1, and what to write here. The model is the same: agents, turns, messages.

## Five differences to know first

1. **An agent has an id.** `add` gives it, and `send` takes it. A name is free, and several agents may have the same one:
   `send_by_name` writes to the first, or to all with `{.m_to_all = true}`.
2. **Answer the sender by its id**: `send(message->sender(), "pong")`. Its name is `sender_name()`.
3. **What an agent shows is a type of yours**, not a dictionary of texts. So is what the environment shares.
4. **There is no `See`.** An agent looks at the others when it needs to, in `action` or `default_action`.
5. **In parallel, the agents of a turn see the others as they were when it began.** In sequence, at once, as in C#.

## Agent

| C# | C++ |
|---|---|
| `Setup()`, `Act(message)`, `ActDefault()` | `setup()`, `action(message)`, `default_action()` |
| `Send(name, content)` | `send(id, content)`, or `send_by_name(name, content)` |
| `Send(name, contentObj)` | the same `send`, with a JSON value or a type that has a `to_json()` |
| `SendToMany(names, content)` | `send(ids, content)` |
| `Broadcast(content, includeSender)` | `broadcast(content, {.m_include_sender = true})` |
| `Observables["x"] = "3"` | `show(Position{3})` |
| `See(observableAgents)` | `for (const auto& l_seen: look<Position>())`, where you need it; to be told of the changes only, `watch<Position>(function)` once, in `setup()` |
| `PerceptionFilter(observed)` | an `if` in that loop; for a distance, `look(distance)` in [a space](SPACES.md) |
| `Environment.Memory["x"]` | `shared<World>()` to read, `change<World>(function)` to write |
| `Stop()` | `stop()` |
| `Move(container)`, `CanMove(container)` | `move(environment_id)`, `can_move(environment_id)`; `find_environment(name)` gives the id |
| `SaveState()`, `LoadState(state)` | `save_state()`, `load_state(state)`, in JSON |
| `Name`, `Environment` | `name()`, `environment()` |
| `Send(name, content, conversationId)`, `message.ConversationId` | `send(id, content, {.m_conversation_id = "order 12"})`, `message->conversation_id()`; to wait for the answers to a question, `ask(ids, content, turns, then)` |

## Environment

| C# | C++ |
|---|---|
| `new EnvironmentMas(noTurns: 100)` | `cam::Environment l_environment({.m_turns = 100});` |
| `delayAfterTurn`, `rand` | `m_delay_after_turn`, `m_seed` |
| `parallel: true`, the default in both | `.m_mode = cam::Mode::Parallel` |
| `parallel: false` | `.m_mode = cam::Mode::SequentialRandom` |
| `parallel: false, randomOrder: false` | `.m_mode = cam::Mode::Sequential` |
| `Add(new Ping(), "ping")` | `add<Ping>("ping")`, which gives the id |
| `Remove(agent)`, `Remove(name)` | `remove(id)` |
| `Start()`, `Continue(turns)` | `start()`, `continue_simulation(turns)` |
| `Memory["x"] = value` | `share(World{...})`, once, before `start()` |
| `NoAgents`, `AllAgents()` | `agents_count()`, `all_agents()` |
| `FilteredAgents(fragment)`, `RandomAgent()` | `agents_by_fragment(fragment)`, `random_agent()` |
| `TurnFinished(turn)`, `SimulationFinished()` | `turn_finished(turn)`, `simulation_finished()` |
| `AllContainers()` | `environments()` |

## Message

| C# | C++ |
|---|---|
| `message.Content` | `message->as_text()` |
| `message.ContentObj` | `message->as_json()`, then `get<Offer>()` for a type that has a `from_json()` |
| `message.Sender`, `Receiver` | `sender()` and `sender_name()`, `receiver()` |
| `message.Format()` | `format(message)`, in an agent |
| `Parse(out action, out List<string> parameters)` | `const auto [l_action, l_parameters] = message->parse();` |
| `Parse(out action, out string parameters)` | `parse_rest()` |
| `Parse1P(out action, out parameter)` | `parse_one()` |

## Several programs

The C# needs a server and a container per program. Here, the environments of one program meet by themselves, and those
of several programs with [one setting](NETWORK.md). `SendRemote` becomes a plain `send` to the id of an agent, wherever it
is.

To talk with a system in C# that runs already, join its server: [NETWORK.md](NETWORK.md#with-a-system-in-c).

## What is new

`ask` and `after`, spaces, pause and step, a simulation in the background, requests to the environment, REST and MQTT
adapters, a console: [CONCEPTS.md](CONCEPTS.md) explains them one by one, with what you did in C#. The examples of the C# are ported line by line in
[`Examples/tests/iso/ports/`](../Examples/tests/iso/README.md), and compared with the original.
