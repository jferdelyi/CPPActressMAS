# The public API

What a program calls, on one page: first [what you may want to do](#i-want-to), then every class and function.
All of it is in the namespace `cam`; `#include <CPPActressMAS/Environment.h>` brings the environments, the agents and
the messages. Coming from the C#: [docs/FROM_CSHARP.md](docs/FROM_CSHARP.md);
what is new, and why: [docs/CONCEPTS.md](docs/CONCEPTS.md).

## I want to...

The last column opens the code of an example.

**Write an agent**

| I want to | I write | Example |
|---|---|---|
| act when nothing came | `void default_action() override`, called at a turn without a message; `action` is called otherwise | [01](Examples/01-hello/main.cpp) |
| answer a message | `void action(const cam::MessagePointer& message) override`, then `send(message->sender(), "pong")` | [02](Examples/02-messages/main.cpp) |
| write to one agent, to several | `send(id, "hello")`, `send(ids, "hello")` | [19](Examples/19-rumour/main.cpp) |
| write to a name, to everyone | `send_by_name("pong", "ping")`, `broadcast("hello")` | [03](Examples/03-broadcast/main.cpp) |
| send a type of mine | `send(id, order)`, with a `to_json()` for `Order` | [04](Examples/04-objects/main.cpp) |
| ask, and go on with the answers | `ask(ids, "price?", 5, [this](const Replies& replies) { ... })` | [12](Examples/12-contract-net/main.cpp) |
| do something later | `after(3, [this] { ... })` | [19](Examples/19-rumour/main.cpp) |
| let the others see something | `show(Light{true})` | [05](Examples/05-observables/main.cpp) |
| see the others | `for (const auto& seen: look<Light>())`, `look<Light>(id)` for one of them | [19](Examples/19-rumour/main.cpp) |
| be told when they change | `watch<Light>([this](const cam::Change<Light>& light) { ... })`, once, in `setup()` | [05](Examples/05-observables/main.cpp) |
| read, change what belongs to all | `shared<Board>().m_price`, `change<Board>([](Board& board) { board.m_price++; })` | [20](Examples/20-market/main.cpp) |
| draw at random | `random().below(6)`, `random().chance(0.3)` | [14](Examples/14-predator-prey/PredatorPrey.hpp) |
| leave | `stop()` | [01](Examples/01-hello/main.cpp) |

**Give it a place**, if it needs one

| I want to | I write | Example |
|---|---|---|
| a grid of cells | `environment.create_space<cam::Grid<View>>(40, 30)` | [13](Examples/13-game-of-life/GameOfLife.hpp) |
| a plane, at any point | `environment.create_space<cam::Plane<View>>(120.0, 75.0, 6.0)` | [18](Examples/18-flock/Flock.hpp) |
| a space of mine | `cam::Space<View, MyMap>` | [docs/SPACES.md](docs/SPACES.md) |
| look around, move | `look(distance)`, `move_to(place)` | [18](Examples/18-flock/Flock.hpp) |
| draw it in a window | `space.picture()` | [13](Examples/13-game-of-life/main.cpp) |

**Run it**

| I want to | I write | Example |
|---|---|---|
| run 100 turns | `cam::Environment environment({.m_turns = 100})`, `environment.add<Ping>("ping")`, `environment.start()` | [21](Examples/21-dispatch/main.cpp) |
| share a value with the agents | `environment.share(Board{})` | [20](Examples/20-market/main.cpp) |
| get the same run each time | `{.m_mode = cam::Mode::Sequential, .m_seed = 1}` | [21](Examples/21-dispatch/main.cpp) |
| answer the outside | `environment.answer("temperature", function)`, `environment.answer_by("order", "valve")` | [06](Examples/06-ask/main.cpp) |
| ask from outside | `client.ask("building", "temperature", {}, std::chrono::seconds{5}).get()` | [06](Examples/06-ask/main.cpp) |
| go on while it runs | `const cam::Run run = environment.start_in_background()` | [13](Examples/13-game-of-life/main.cpp) |
| hold it, play one turn, go on | `pause()`, `step()`, `resume()` | [window](Examples/window/Window.hpp) |

**Join other programs**

| I want to | I write | Example |
|---|---|---|
| talk to another program | `cam::transports::enable_all()` once, then `{.m_network = {.m_protocol = cam::Protocol::Zenoh}}` | [09](Examples/09-network/main.cpp) |
| move an agent there | `move(*find_environment("north"))`, with `save_state()` and `load_state(state)` | [08](Examples/08-migration/main.cpp) |
| read a running system | `cam::Client`, or the [tools](tools/README.md) | [10](Examples/10-admin/main.cpp) |
| encrypt, and choose who joins | `m_ca_file`, `m_certificate_file`, `m_key_file` in `m_network` | [how](docs/CERTIFICATES.md) |
| join a REST or MQTT bus | `environment.attach(adapter)` | [11](Examples/11-adapter/main.cpp) |

## The classes

Each name links to its header, where every parameter is described. The same text, with a usage for each function, makes
[the reference](https://jferdelyi.github.io/CPPActressMAS/). To make it yourself, with Doxygen:
`cmake --build --preset core --target cam_docs`, then `build/core/docs/html/index.html`.

| Class | What it is |
|---|---|
| [`Agent`](#agent) | what you write: it receives messages, sends some, and stops |
| [`Environment`](#environment) | runs the agents turn by turn, and links them to the other programs |
| [`Message`](#message) | what an agent receives |
| [`Grid`, `Plane`, `Space`, `Situated`](#spaces) | where agents stand, for those that need a place |
| [`Run`](#environment), [`Random`](#random), [`print`](#agent) | a simulation in the background; its draws; a line printed whole |
| [`Client`](#client) | asks the environments without running any agent |
| [`Adapter`](#adapter) | joins an environment to an external bus |
| [The settings](#the-settings) | `EnvironmentConfig`, `NetworkConfig`, `SendOptions`... |
| [The network](#the-network) | errors, counters, and what a new transport needs |

## Agent

[`Agent.h`](include/CPPActressMAS/Agent.h). Derive from it and override what you need. Start with
[01-hello](Examples/01-hello/README.md).

**What you override**

| Function | When it is called |
|---|---|
| `setup()` | once, at the first turn of the agent, and again after a move |
| `action(message)` | for each message received |
| `default_action()` | at a turn that brought nothing: no message, no replies for an `ask`, no `after` that is due |
| `move_failed(error)` | when a move did not take place: the agent goes on here |
| `save_state()`, `load_state(state)` | when the agent moves, or when you save it |

**What you call**

| Function | What it does |
|---|---|
| `send(id, content)`, `send(ids, content)` | sends to one agent, or to each agent of a list |
| `send_by_name(name, content)` | sends to the first agent of that name; `{.m_to_all = true}` as last parameter: to all of them |
| `send_by_fragment_name(fragment, content)` | the same, for the names that hold a fragment |
| `broadcast(content)` | sends to every other agent |
| `stop()` | leaves the environment |
| `move(environment_id)`, `can_move(environment_id)` | moves to another environment; says whether it may |
| `show(view)` | shows something to the others: any type of the program |
| `look<View>()`, `look<View>(id)` | the agents that show this type; what one of them shows |
| `watch<View>(then)`, `watch<View>(id, then)` | `then` hears of each change of what they show, or of what one of them shows |
| `unwatch<View>()` | hears of it no more |
| `shared<T>()`, `change<T>(function)` | reads, changes a value that the environment shares |
| `ask(ids, content, turns, then)` | asks one agent or several; `then` receives the replies, once all came or after that many turns |
| `after(turns, then)`, `turn()` | does something later; the number of the turn |
| `find_environment(name)` | the id of another environment, once it is online |
| `random()` | the [draws](#random) of the simulation |
| `cam::print(parts...)` | prints one line, whole, whatever the other threads print |
| `id()`, `name()` | its identity |
| `agents_by_name(name)`, `agent_by_name(name)`, `agents_by_fragment(fragment)`, `all_agents()` | find the others |
| `agent_name(id)`, `agents_count()` | the name of another agent; how many there are |
| `format(message)` | a message as `[sender -> receiver]: content` |
| `environment()` | the environment it runs in |
| `is_setup()`, `is_dead()`, `is_in_transit()` | its state |

A [content](include/CPPActressMAS/Message.h) is a text, a JSON value or a list in braces, a type of the program with its
`to_json()`, bytes (`std::vector<std::uint8_t>`), or a shared `Text`: `send(id, {{"state", "ready"}})`.

**Shared values**: any type of the program. In `Parallel`, every agent of a turn reads the value of its beginning, and the
changes of all of them add up for the next one. In the sequential modes, a change is read at once
([20-market](Examples/20-market/README.md)).

**Questions**: `ask` never holds the agent back, and its replies go to `then`, not to `action()`
([12-contract-net](Examples/12-contract-net/README.md)). Who receives a question replies to its sender, as to any message.
That sender is an address made for this question alone: reply to it, do not keep it. A silent agent costs the delay, no
more; a reply that comes too late is dropped.

**Show and look**: `show(Light{true})` replaces what the agent showed of that type; `for (const auto& l_seen: look<Light>())`
goes through the others that show one, each with its `m_view`, its `m_id` and its `m_name`
([`Look.h`](include/CPPActressMAS/Look.h): `begin()`, `end()`, `empty()`). No position is needed: agents tied by relations
share them, and look by id ([19-rumour](Examples/19-rumour/README.md)). In `Parallel`, every agent of a turn sees what the
others showed before it; in the sequential modes, a view is seen at once
([05-observables](Examples/05-observables/README.md)). **A view is a state, not an event**: shown twice in a turn, only the
last one is seen in `Parallel`. For what must not be missed, send a message. A view does not travel with an agent that
moves: show it again in `load_state()` or `setup()`. With a `to_json()`, a view is also read from outside, as the
`observables` of [docs/ADMIN.md](docs/ADMIN.md).

**Watch**: `then` receives a `Change` ([`Look.h`](include/CPPActressMAS/Look.h)): `m_view`, null once the agent stopped or
left, `m_id` and `m_name`. It is called at the start of a turn of the agent that watches: first for what is shown already,
then for each view shown again. In `Parallel`, that is the turn after the change. `watch` belongs in `setup()`: an agent
that moves leaves it behind. When to prefer `look`: [docs/CONCEPTS.md](docs/CONCEPTS.md#watching).

## Environment

[`Environment.h`](include/CPPActressMAS/Environment.h). Built from an [`EnvironmentConfig`](#the-settings).

**Run**

| Function | What it does |
|---|---|
| `start()` | runs the turns, until the last one, `stop()`, or no agent left |
| `start_in_background()` | the same in a thread of its own; gives a `Run` |
| `continue_simulation(turns)` | runs further once it ended |
| `stop()` | ends at the next turn boundary, from any thread |
| `pause()`, `step(turns)`, `resume()`, `is_paused()` | hold the turns, play some, go on |
| `turn_finished(turn)`, `simulation_finished()` | to override: called after each turn, and at the end |

**Its agents**

| Function | What it does |
|---|---|
| `add<T>(arguments...)`, `add(agent)` | adds an agent; gives its id |
| `remove(id)`, `get(id)` | removes an agent; gives an agent, to a class derived from the environment |
| `agents_by_name(name)`, `agent_by_name(name)`, `agents_by_fragment(fragment)`, `all_agents()` | find agents |
| `agent_name(id)`, `agents_count()`, `random_agent()` | a name; how many; one at random |
| `seed()`, `random()`, `id()` | the seed of its random order; its [draws](#random); its id |
| `look<View>()` | what the agents show, between two turns |
| `share(value)`, `shared<T>()`, `change<T>(function)` | a value every agent reads and changes, by its type |
| `create_space<S>(arguments...)`, `space<S>()` | makes a [grid, a plane or a space of yours](#spaces) before the agents run; finds it by its type |

**From outside the agents**

| Function | What it does |
|---|---|
| `answer(request, function)` | declares a request the outside may make; the function answers it, between two turns ([06-ask](Examples/06-ask/README.md)) |
| `answer_by(request, agent_name)` | the same, answered by an agent, in its own time; nobody outside sees which one |
| `make_public(id)`, `make_private(id)` | opens an agent to the outside, by its name and its id; closes it again |
| `ask(request, content, timeout)` | makes a request, or asks a public agent by its name; a `FutureReply`, the `std::future` of its answer |
| `ask_environment(id, request, timeout)` | asks another environment what it is, or to act ([docs/ADMIN.md](docs/ADMIN.md)) |
| `send(sender, id, content)`, `send_by_name(sender, name, content)`, `send_by_fragment_name(...)`, `broadcast(sender, content)` | send as an agent does, in the name of `sender`; for the program that holds the environment only |
| `attach(adapter, role)`, `detach(name)` | joins an [adapter](#adapter), removes it |

- **An agent is private, unless its environment opens it.** Another program, or a bus behind an adapter, makes the requests
  declared here and reaches the public agents. The rest is refused, and counted (`m_rejected`).
  [Public and private](docs/CONCEPTS.md#public-and-private) says who sees what.
- **An `ask` fails** with `UnknownDestination` (nobody answers that request), `Timeout`, or `Cancelled` (the environment
  ended first, or the function threw: only `on_delivery_failure` is told why). A reply that comes too late is dropped, and counted. Never wait for its future inside an agent: that holds the
  simulation.
- **With no agent left**, `start()` returns. With `m_stop_if_empty = false`, it sleeps until something arrives.
- **An exception of an agent** leaves `start()`: at once in the sequential modes; in `Parallel`, at the end of the turn,
  with those of the others, in an `AggregateException`.

A [`Run`](include/CPPActressMAS/Run.h) stops its simulation and waits for its end when it goes away: declare it after its
environment. `wait()` waits without stopping, and gives the exception that ended the simulation, if any.

**With other programs** ([docs/NETWORK.md](docs/NETWORK.md))

| Function | What it does |
|---|---|
| `connect()`, `connect(transport)`, `disconnect()`, `is_connected()` | joins its network, leaves it |
| `set_network(network)`, `network()` | the network it uses |
| `environments()` | the other environments it knows |
| `wait_for_environment(name, delay)` | waits for one of them; its id, or nothing after the delay |
| `statistics()` | what it sent, received, lost |
| `register_agent_type<T>(name)`, `is_agent_type_registered(name)` | the types of agent that may arrive; from a network, only those registered here |
| `set_transport_factory(factory)`, `set_environment_factory(factory)` | opens a transport of yours; creates an environment when a tool asks |
| `on_environment_joined(...)`, `on_environment_left(...)`, `on_transport_event(...)`, `on_delivery_failure(...)` | to override: what happens on the network |

## Spaces

To include only if some agents stand somewhere: [`Grid.h`](include/CPPActressMAS/Grid.h) for cells,
[`Plane.h`](include/CPPActressMAS/Plane.h) for points, [`Space.h`](include/CPPActressMAS/Space.h) for a space of yours. An agent
needs no place: it sends, shows, looks and shares without one, and any agent may read a space. Start with
[13-game-of-life](Examples/13-game-of-life/README.md) for a grid, [18-flock](Examples/18-flock/README.md) for a plane;
[docs/SPACES.md](docs/SPACES.md) says how to write one.

``` cpp
using Meadow = cam::Grid<View, Ground>;                       // what an agent shows; what a cell is made of, if anything
class Sheep : public cam::Situated<Meadow> { public: using Situated::Situated; /* ... */ };
auto& meadow = environment.create_space<Meadow>(40, 30);
meadow.add<Sheep>({2, 5}, "dolly");                           // its id, or nothing if the cell is taken

using Sky = cam::Plane<View>;                                 // 100 by 60, for birds that look 5 around them
auto& sky = environment.create_space<Sky>(100.0, 60.0, 5.0, cam::Edges::Joined);
```

**`Situated`, what an agent of a space adds to [`Agent`](#agent)**

| Function | What it does |
|---|---|
| `Situated(name, view)` | made with the first thing it shows |
| `here()`, `space()` | its place; its space |
| `look(distance)` | the agents around it: on a grid, 1 for the eight cells beside; in a plane, the radius of a circle |
| `show(view)` | shows something else |
| `move_to(place)` | goes to a place; false if it is taken or outside |
| `take_over(place)` | takes the place of another agent, which leaves the environment |

**`Space`, what a grid, a plane and yours do**

| Function | What it does |
|---|---|
| `add<T>(place, arguments...)` | adds an agent in a place; gives its id, or nothing |
| `size()`, `map()` | how many agents stand there; its geometry |
| `holds(place)`, `is_free(place)` | is it in the space; may an agent go there |
| `view(place)`, `look(place, distance)` | what the agent of a place shows, or null; the agents around |
| `count(condition)` | how many agents show something that fits |
| `ground(place)`, `change_ground(place, function)`, `change_all_ground(function)` | reads, changes the ground |
| `allow_many(place)` | lets several agents stand there, where others do not |
| `picture()` | a copy of the whole space, for a window, from any thread |

**What each one adds**

| Function | What it does |
|---|---|
| `Grid::width()`, `height()` | its columns, its rows |
| `Grid::beside(cell, condition)`, `free_beside(cell)` | those of the four cells beside that fit; that are free |
| `Plane::width()`, `height()` | its sides |
| `Plane::offset(from, to)`, `distance(from, to)` | the shortest way from a point to another, across a joined edge; its length |

- **A `Cell`** is `{column, row}`, from 0. **`Cells`** holds four of them at most: `begin()`, `end()`, `size()`, `empty()`,
  `push_back(cell)`; `random().pick(cells)` draws one. **A `Point`** is `{x, y}`.
- **The `Edges`** of a plane are `Walls`, or `Joined`: whoever leaves by one side comes back by the other.
- **An agent seen** (`Space::Seen`) has its `m_place`, its `m_view` and its `m_id`.
- **A `Picture`** has its `m_agents`, with the same three, and `ground(place)`. While a simulation runs, it is the space at
  the end of the last turn; the very first one may be empty.
- **In the sequential modes**, everything is seen at once. **In `Parallel`**, every agent of a turn sees the space of its
  beginning; a cell is taken at once, by one agent only, and the cell left is free from the next turn.
- **`allow_many`, `change_all_ground` and `create_space`** are for the program, between two turns or before the start: they
  throw while the agents run.

**The map of a space** ([`Map.h`](include/CPPActressMAS/Map.h)) is its geometry, all that a new one writes: `boxes()`,
`box(place)`, `accept(place)`, `around(place, distance)`, `reaches(from, to, distance)`, and a `row()` if it wishes. A
`Block` is a rectangle of boxes, from `begin()` to `end()`. `GridMap` and `PlaneMap` are those of the grid and the plane.

## Random

[`Random.h`](include/CPPActressMAS/Random.h). `random()` in an agent, or that of its environment: in the sequential modes, the
same run for the same seed. In `Parallel`, each thread draws its own series.

| Function | What it gives |
|---|---|
| `below(count)` | an integer from 0 to `count - 1` |
| `between(low, high)` | a number from `low` to `high`, `high` excluded |
| `chance(probability)` | true that often: 0.3 is three times out of ten |
| `pick(list)` | one of a list, or nothing when it is empty |
| `next()` | 64 bits |

## Message

[`Message.h`](include/CPPActressMAS/Message.h). An agent receives a `MessagePointer`, used as a pointer (`reset()`, `swap(other)`).

| Function | What it gives |
|---|---|
| `kind()` | what it carries: a text, a JSON value, bytes or nothing |
| `as_text()`, `as_json()`, `as_bytes()` | the content, empty when it is of another kind |
| `content()`, `to_json()` | the content as it was given; as JSON whatever its kind |
| `sender()`, `sender_name()`, `receiver()` | who wrote it, to whom |
| `sender_environment()` | the environment it came from, empty when it is local |
| `conversation_id()` | the conversation its sender put it in (`SendOptions::m_conversation_id`), empty for none |
| `parse()`, `parse_rest()`, `parse_one()` | a text cut into an action and its parameters |
| `to_string()`, `format()` | to print it |

`Text` is an immutable text that several messages share. [`AgentId`](include/CPPActressMAS/AgentId.h) is the id of an agent:
at most 15 characters (`str()`, `view()`, `size()`, `empty()`, `hash()`, `AgentId::parse(text)`, `AgentId::generate()`).
It is written in JSON as a string (`to_json`, `from_json`).

## Client

[`Client.h`](include/CPPActressMAS/Client.h). Joins a namespace when it is built, leaves it when it is destroyed
([10-admin](Examples/10-admin/README.md)).

| Function | What it does |
|---|---|
| `environments()`, `wait_for_environment(name, delay)` | the environments of the namespace; waits for one of them |
| `ask(environment, request, content, timeout)` | makes a request that this environment answers; its name or its id ([06-ask](Examples/06-ask/README.md)) |
| `ask_environment(id, request, timeout)` | administers it, as far as it allows ([docs/ADMIN.md](docs/ADMIN.md)) |
| `attach(adapter)`, `detach(name)` | carries an adapter: a gateway |
| `id()` | its id |

## Adapter

[`Adapter.h`](include/CPPActressMAS/Adapter.h). Use one that exists, or derive from `Adapter`
([docs/ADAPTERS.md](docs/ADAPTERS.md), [11-adapter](Examples/11-adapter/README.md)).

| Class | What it is |
|---|---|
| [`RestAdapter`](transports/adapter/rest/RestAdapter.h) | HTTP paths, with a token (`m_token`), over TLS with a certificate; its settings `RestAdapterConfig`; `port()`, `statistics()` |
| [`MqttAdapter`](transports/adapter/mqtt/MqttAdapter.h) | MQTT topics, over TLS with `m_tls`; its settings `MqttAdapterConfig`; `statistics()` |
| `AdapterRoute` | from a path or a topic (`m_pattern`) to a request (`m_request`); of the environment `m_environment` when a client carries the adapter |
| `Adapter` | to write your own: `name()`, `open(context)`, `close()`, `receive(message)` |
| `AdapterContext` | what `open` receives: `ask(request, ...)`, `tell(request, content)` for an order without an answer, `send(id, content)` to reply to an agent, `id()`, `name()` |

## The settings

Structures written with designated initializers:

``` cpp
cam::Environment l_environment({.m_turns = 100, .m_network = {.m_protocol = cam::Protocol::Zenoh}});
```

**[`EnvironmentConfig`](include/CPPActressMAS/EnvironmentConfig.h)**

| Field | Default | What it sets |
|---|---|---|
| `m_turns` | 0 | the last turn; 0: no limit |
| `m_mode` | `Parallel` | `Parallel`: several threads; `Sequential`: in order; `SequentialRandom`: in a new order each turn ([which is the fastest](docs/PERFORMANCE.md#which-mode-is-the-fastest)) |
| `m_delay_after_turn` | 0 | a wait after each turn, in ms |
| `m_seed`, `m_random` | drawn, `Mt19937` | the random order: its seed, its generator (`DotNet` follows the C#) |
| `m_network`, `m_endpoint` | none | the network; the name and the limits of the environment on it |
| `m_stop_if_empty` | true | false: goes on with no agent, and waits |
| `m_run_setup_separately` | true | false: `setup()` and the first action in the same turn |
| `m_accepted_agent_types` | from the machine: all; from a network: those registered | the types of agent that may arrive |
| `m_admin`, `m_admin_rights` | on; the machine acts, the network reads | the administration channel ([`AdminRights`](include/CPPActressMAS/AdminRights.h)) |

**[`NetworkConfig`](include/CPPActressMAS/NetworkConfig.h)**

| Field | Default | What it sets |
|---|---|---|
| `m_protocol` | `None` | `None`, `Loopback`, `Zenoh`, `Mqtt`, `Mqtts`, `ActressMas`; `protocol_of(name)` reads one from a text |
| `m_host`, `m_port` | 127.0.0.1, that of the protocol | the meeting point |
| `m_namespace` | `default` | who meets whom |
| `m_codec` | `Protobuf` | the encoding on the wire: `Protobuf`, `Compact`, `Json` |
| `m_username`, `m_password`, `m_mqtt_version` | none, `V5` | MQTT |
| `m_ca_file`, `m_certificate_file`, `m_key_file`, `m_verify_peer` | the system, none, none, true | who signed the others, who you are ([how](docs/CERTIFICATES.md)): Zenoh asks for the three, `Mqtts` for what its broker wants |
| `m_container` | none | the name on an ActressMAS server |

**`AdminRights`**: what a request may do, `AdminRole::None`, `Read` or `Act`, when it comes from this machine
(`m_machine`, `Act` by default) or from a network (`m_network`, `Read`).

**[`EndpointConfig`](include/CPPActressMAS/Network.h)**, the `m_endpoint` of an environment. Its name, `m_name`, is the only one
most programs set.

| Field | Default | What it sets |
|---|---|---|
| `m_name` | none | the name the other environments find it by |
| `m_inbox_capacity`, `m_outbox_capacity` | 65536 | how many messages may wait to come in, to leave |
| `m_flush_max_messages`, `m_flush_max_time` | no limit, 50 ms | how much leaves at the end of a turn |
| `m_dedup_window`, `m_reorder_capacity`, `m_reorder_turns` | 4096, 256, 2 | duplicates recognized, messages held for a missing one, for how many turns |
| `m_migration_timeout`, `m_accept_hold_timeout`, `m_commit_retry` | 5 s, 15 s, 1 s | the delays of an agent that moves |
| `m_forward_grace_turns` | 10 | how long the messages for an agent that left follow it |

**[`SendOptions`](include/CPPActressMAS/Network.h)**, the last parameter of every send: `m_scope`
(`Scope::Network` to reach the other environments), `m_to_all`, `m_encoding`, `m_include_sender`,
`m_conversation_id`.

## The network

The first three names are in `cam`, the others in `cam::transport`, for a program that handles its network itself.

| Name | What it is |
|---|---|
| [`Result<T>`](include/CPPActressMAS/Result.h) | a value or an `Error`: `has_value()`, `value()`, `error()`; an `if` tells them apart |
| [`EnvironmentInfo`, `Statistics`](include/CPPActressMAS/Network.h) | another environment; the counters |
| [`TransportError`](include/CPPActressMAS/Result.h) | thrown by `start()` when the network cannot be joined |
| [`open(url)`, `open_unshared(url)`](include/CPPActressMAS/transport/Facade.h) | a transport opened by hand |
| [`enable_all()`](transports/transport/all/Transports.h) | in `cam::transports`: to call once, before the first connection over a network |
| [`Transport`](include/CPPActressMAS/transport/Transport.h), [`register_scheme(...)`](include/CPPActressMAS/transport/Facade.h) | to write a transport ([how](docs/NETWORK.md#adding-a-transport)) |

**To write a transport**

| Name | What it is |
|---|---|
| `Transport` | to override: `open()`, `close(timeout)`, `attach(endpoint)`, `detach(endpoint)`, `publish(sender, address, envelope)`, `capabilities()`, `config()`, `node_id()`, `codec()`, `name()`, and `is_connected()` if the link may be lost |
| [`EndpointRegistry`](include/CPPActressMAS/transport/Transport.h) | the environments attached here: `add`, `remove`, `is_local`, `with`, `for_each`, `deliver_locally` |
| [`PresenceCache`](include/CPPActressMAS/transport/network/PresenceCache.h) | the last presences, for a newcomer: `remember`, `forget`, `find`, `replay`, and `fold_directory(...)` |
| [`Worker`](include/CPPActressMAS/transport/network/Worker.h) | a thread and its jobs: `start`, `stop`, `post` |
| [`Facade.h`](include/CPPActressMAS/transport/Facade.h) | the URLs: `parse_url(url)`, `schemes()` |
| [`Types.h`](include/CPPActressMAS/transport/Types.h) | `Address` (`to_key()`, `parse(key)`), `Capabilities`, `TransportConfig` (beyond the network settings: `m_connect_timeout`, `m_machine`, `m_active_read`, `m_session_expiry`, `m_max_envelope_bytes`) |
| Errors | `make_error(...)`, `to_string(...)` ([`Result.h`](include/CPPActressMAS/Result.h)); `transport_failure(...)`, `invalid_envelope(...)` ([`Types.h`](include/CPPActressMAS/transport/Types.h)) |
| [`Envelope.h`](include/CPPActressMAS/transport/Envelope.h) | what travels: `Envelope` (`effective_sender_environment()`), `to_address_kind(...)`, `to_stream_kind(...)` |
| Checks of a text | `is_valid_namespace(text)`, `is_valid_identifier(text)`, `is_canonical_uuid(text)` |

**The types of agent that travel**: `CAM_AGENT_TYPE(T)` ([`AgentTypes.h`](include/CPPActressMAS/AgentTypes.h)) names one. The class
`AgentTypes` holds those of the process: `add`, `add_automatic`, `catalogue`, `names`, `name_of`, `factory_of`.

[`AggregateException`](include/CPPActressMAS/AggregateException.h) holds the exceptions of a parallel turn (`exceptions()`).
