# The administration channel (cam-admin, version 1)

The administration channel lets a tool look at a running multi-agent system and drive it without writing code: the
environments of a namespace, their agents, one agent with its observables and its saved state; and, for a client
allowed to act, pause an environment, run it turn by turn, add, remove or move an agent, create an environment or stop
one. It is part of the protocol of CPPActressMAS, so a client in any language (the `cam` command line and the console,
in Rust) speaks it with nothing but envelopes and JSON values.

## How a request travels

A request is an ordinary message of the protocol, addressed to an environment instead of an agent:

| Envelope field | Value |
|---|---|
| `kind` | `Message` |
| `target_kind` | `Environment` |
| `target_id` | the id of the environment asked |
| `sender_agent` | a reply address of the client: an agent id (at most 15 characters) that no agent has, new for each request |
| `sender_environment` | the id of the sender: an environment, or a client (a member of the space that hosts no agent) |
| `content_encoding`, `content` | the request, a JSON value (see Encodings) |

The environment answers at its next turn boundary, while none of its agents runs, so reading never disturbs the
simulation and an action applies between two turns. The answer is a message by id from the agent id `cam-admin` to the reply address, sent back to the
environment the request came from. A client knows an environment from its presence (the list of the environments of
the namespace); a request to an unknown environment is not sent.

**Environments only.** A client ([`PROTOCOL.md`](PROTOCOL.md), A client) has no administration channel and is in no list
of environments: a request aimed at one ends at once, `UnknownDestination` in C++ and `unknown environment` in the Rust
tools, and a client that receives one anyway (a tool written before version 1.2 of the protocol) counts it as rejected,
with no answer.

**From inside the environment, by its name.** The service also answers a message sent to its name, `cam-admin`, from its
own environment: an adapter reaches it with a route to that name and the payload alone ([`ADAPTERS.md`](ADAPTERS.md)), so
any bus (MQTT, HTTP) exposes it without code of its own. The request is the same JSON value (or a JSON text, answered
with a text), answered at the next turn boundary to its sender. The name is reserved: no agent nor adapter takes it (an
agent of that name is refused when added or when it arrives by migration). An adapter carried by a client has no such
service to ask: its request by name ends in `UnknownDestination`. A fragment of the name, a broadcast, or the
name in a message that comes through the transport (whatever environment it names as its origin) never reaches the
service: from elsewhere, a request is addressed to the id of the environment, and has the role of the way it came
(see Who can read and act).

**From another program**, the environment is first open to it: `Protocol::Loopback` for those of this machine, a network
for the others ([`NETWORK.md`](NETWORK.md)).

From a terminal, `cam` does all of this (`cam env info site`, `cam agent info site sensor-1`, `cam env pause site`,
`cam agent move site sensor-1 labo`:
[`tools/cam`](../tools/cam/README.md)); the envelopes, the flows and the machine bus under a request are in
[`PROTOCOL.md`](PROTOCOL.md). From C++, `Environment::ask_environment(id, request, timeout)` and
`cam::Client::ask_environment` do all of this and give the answer as a `std::future`. A client that hosts no agent is a `cam::Client`:

``` cpp
const cam::Client l_client({.m_protocol = cam::Protocol::Zenoh, .m_namespace = "site-lyon"});
for (const auto& l_info: l_client.environments()) {
	auto l_reply = l_client.ask_environment(l_info.m_id, cam::json{{"cam-admin", 1}, {"op", "agents"}}, std::chrono::seconds(2));
	if (const auto l_result = l_reply.get(); l_result) {
		std::cout << l_result.value()->as_json().dump() << std::endl;
	}
}
```

## Encodings

The request is a JSON value; it travels in any content encoding of the protocol: `Json` (JSON text), `MessagePack`,
`CBOR`, `BSON`, `UBJSON`, `BJData`, or `Text` holding a JSON text. **The answer takes the encoding of the request**: a
client that sends text reads text, a client that sends MessagePack reads MessagePack. The envelope itself uses the codec
of the namespace (`protobuf`, `compact` or `json`), as every message does.

## Requests and answers

Every request and every answer carries `"cam-admin": 1`; an answer repeats `"op"`. An answer with `"error"` says why the
request failed; any other field of it may be missing then.

### `environment`

```json
{"cam-admin": 1, "op": "environment"}
```

```json
{"cam-admin": 1, "op": "environment", "id": "44f90293-9299-4c04-bfd1-0a4fa4f1ad0d", "name": "site",
 "namespace": "admin-probe", "node": "a1b2c3d4", "mode": "parallel", "boundaries": 1532, "agents": 3,
 "paused": false, "role": "act",
 "statistics": {"sent": 12, "received": 9, "delivered": 9, "duplicates": 0, "out_of_order": 0, "lost": 0,
                "rejected": 0, "inbox_overflow": 0, "outbox_overflow": 0, "forwarded": 0,
                "unknown_destination": 0, "stale_control": 0, "migrations_completed": 0,
                "migrations_failed": 0, "migrations_unconfirmed": 0}}
```

`mode` is `parallel`, `sequential` or `sequential_random`; `boundaries` counts the turn boundaries seen so far;
`paused` says whether the environment is paused (below), `role` what the client may do there (Who can read and act);
`statistics` are those of its transport (empty on the loopback joined without configuration). Of the migrations:
`migrations_completed` counts the agents that arrived and started, and those that left once their destination proved
their start; `migrations_failed` the refused, timed out and released ones; `migrations_unconfirmed` the agents that left
without that proof (they run in their destination, or nowhere if it crashed); `stale_control` the answers about a
migration already over ([`PROTOCOL.md`](PROTOCOL.md), Migration).

### `agents`

```json
{"cam-admin": 1, "op": "agents"}
```

```json
{"cam-admin": 1, "op": "agents", "agents": [
  {"id": "MmNKy9XnjAp6KcS", "name": "sensor-1", "type": "Sensor", "state": "alive"},
  {"id": "zvYuAmsNHQBfsDD", "name": "sensor-2", "type": null, "state": "alive"}]}
```

`type` is the wire name of the agent type (`null` for a type without one); `state` is `alive`, `dead` or `transit`.

With `"observables": true`, each agent also gives its `observables`, as `agent` does, so a tool that draws every agent
(the window of the wanderers reads their positions several times a second) asks once per environment instead of once per
agent:

```json
{"cam-admin": 1, "op": "agents", "observables": true}
```

```json
{"cam-admin": 1, "op": "agents", "agents": [
  {"id": "MmNKy9XnjAp6KcS", "name": "sensor-1", "type": "Sensor", "state": "alive", "observables": {"celsius": 20.5}}]}
```

Without the field, or with `false`, the rows are those above.

### `agent`

```json
{"cam-admin": 1, "op": "agent", "id": "MmNKy9XnjAp6KcS"}
```

```json
{"cam-admin": 1, "op": "agent", "id": "MmNKy9XnjAp6KcS", "name": "sensor-1", "type": "Sensor", "state": "alive",
 "observables": {"celsius": 20.5}, "saved_state": {"celsius": 20.5}}
```

`observables` are the fields of what the agent shows (`Agent::show`), for the types that have a `to_json()`: an empty
object if there is none. A field that several types give is that of the type shown first. An agent that stands somewhere
also gives its place: `x` and `y` in a grid or a plane. `saved_state` is what its `save_state()` returns (`null`, with
an `"error"`, when it throws).

### `types`

```json
{"cam-admin": 1, "op": "types"}
```

```json
{"cam-admin": 1, "op": "types", "types": ["Keeper", "Sensor"]}
```

The wire names of the agent types this environment accepts (`add` builds them, a migration brings them), sorted: those
of the catalogue of the process (`add<T>()`, `CAM_AGENT_TYPE(T)`, `Environment::register_agent_type`), within
`EnvironmentConfig::m_accepted_agent_types` when the environment has that list.

### `pause`, `resume`, `step`

```json
{"cam-admin": 1, "op": "pause"}
{"cam-admin": 1, "op": "step", "turns": 3}
{"cam-admin": 1, "op": "resume"}
```

```json
{"cam-admin": 1, "op": "pause", "paused": true}
{"cam-admin": 1, "op": "step", "paused": true, "turns": 3}
{"cam-admin": 1, "op": "resume", "paused": false}
```

They call `Environment::pause()`, `step(turns)` and `resume()`, which a C++ program may call itself, from any thread.
Paused, the environment runs no turn: at its turn boundary it still answers the channel, takes the messages that come in
and serves its adapters. `step` runs `turns` turns (1 when absent), then holds again; the turns of several `step` add up,
and `resume` drops those not run yet. `stop()` ends a paused simulation, and an environment that stops once it has no
agent still does (`EnvironmentConfig::m_stop_if_empty`). `environment` tells `"paused"`.

### `add`

```json
{"cam-admin": 1, "op": "add", "type": "Sensor", "name": "sensor-4", "saved_state": {"celsius": 19.0}}
```

```json
{"cam-admin": 1, "op": "add", "id": "Qx3vKd8LmN2pRtY", "name": "sensor-4", "type": "Sensor", "state": "alive"}
```

The agent is built from its type, as one that arrives by migration: the factory of the catalogue gives it its name only.
When `saved_state` is given (what its `save_state()` would return, as in the answer to `agent`), it then goes to its
`load_state()`, which sets what its constructor does not. The agent is added
as `add()` adds it: its `setup()` runs at the next turn. The answer gives its id.

### `remove`

```json
{"cam-admin": 1, "op": "remove", "id": "MmNKy9XnjAp6KcS"}
```

```json
{"cam-admin": 1, "op": "remove", "id": "MmNKy9XnjAp6KcS"}
```

As `Environment::remove(id)`, for a removal decided outside the agent: it stops at once and is destroyed at the turn
boundary.

### `move`

```json
{"cam-admin": 1, "op": "move", "id": "MmNKy9XnjAp6KcS", "to": "7d0c1d5e-3a7b-4a8e-9a43-2b1b8f6c7d10"}
```

```json
{"cam-admin": 1, "op": "move", "id": "MmNKy9XnjAp6KcS", "to": "7d0c1d5e-3a7b-4a8e-9a43-2b1b8f6c7d10"}
```

The migration of the agent to the environment `to` (an id), as if the agent called `move()` itself, started at once, even
while the environment is paused. The answer says it started: the agent then shows `"transit"` here while the offer
waits. Once the destination accepts it, it is listed nowhere until it starts there: it then shows in the `agents` of
the destination, where its `setup()` runs again. If the destination refuses it, or releases it, it stays here, or comes
back, and resumes ([`PROTOCOL.md`](PROTOCOL.md), Migration).

### `send`

```json
{"cam-admin": 1, "op": "send", "id": "MmNKy9XnjAp6KcS", "content": "hello"}
```

```json
{"cam-admin": 1, "op": "send", "id": "MmNKy9XnjAp6KcS"}
```

A message to an agent, that it reads at its next turn. A `content` that is a string is a text for the agent; any other
value is JSON. The answer says that the agent has it, not what it does with it. No client writes to an agent without the
channel: this message needs the role act, as every action.

### `create`

```json
{"cam-admin": 1, "op": "create", "name": "zone-5"}
```

```json
{"cam-admin": 1, "op": "create", "name": "zone-5"}
```

An environment is created by its program, not by another environment: the environment asked passes the name to the
factory its program gave it (`Environment::set_environment_factory`), at its turn boundary. The factory builds the
environment, connects it and starts it as the program does for the others; the new one then shows in the presence of
the namespace. A program that gives no factory creates no environment through the channel.

### `stop`

```json
{"cam-admin": 1, "op": "stop"}
```

```json
{"cam-admin": 1, "op": "stop"}
```

As `Environment::stop()`: the answer leaves, then the simulation ends at the next turn boundary and `start()` returns in
the program, which decides what comes next (a program may disconnect the environment, so that it leaves the presence).
Its agents stop with it.

### Errors

| Request | Answer |
|---|---|
| not a JSON object | `{"cam-admin": 1, "error": "a request is a JSON object"}` |
| no `cam-admin` | `{"cam-admin": 1, "error": "no \"cam-admin\" version"}` |
| another version | `{"cam-admin": 1, "error": "version 2 unknown, this environment speaks version 1"}` |
| no `op`, or an unknown one | `{"cam-admin": 1, "error": "no \"op\""}`, `{"cam-admin": 1, "op": "freeze", "error": "unknown operation freeze"}` |
| an operation the role of the client does not allow | `{"cam-admin": 1, "op": "pause", "error": "not allowed", "role": "read"}` |
| `agent`, `remove`, `move` or `send` without `id`, or an unknown one (one already removed, or one that left and waits for the proof of its start elsewhere) | `"no agent \"id\""`, `"unknown agent"` |
| `send` without `content` | `"no \"content\""` |
| `agents` with an `observables` that is not `true` or `false` | `"\"observables\" is true or false"` |
| `step` with a `turns` that is not a whole number from 1 to 2147483647 | `"\"turns\" is a whole number from 1 to 2147483647"` |
| `add` without `type` or `name` | `"no agent \"type\""`, `"no agent \"name\""` |
| `add` of a type this environment does not accept | `"unknown agent type"` |
| `add` named `cam-admin` | `"the name cam-admin is reserved for the administration service"` |
| `add` whose constructor or `load_state()` throws | `"the agent could not be built: …"`, `"load_state failed: …"` |
| `move` without `to` | `"no environment \"to\""` |
| `move` to an environment not known online, to this one, of an agent whose type cannot travel, or already leaving | `"unknown destination"`, `"already in this environment"`, `"unknown agent type"`, `"in transit"` |
| `move` from an environment with no transport | `"not connected"` |
| `create` without `name` | `"no environment \"name\""` |
| `create` to an environment whose program gave no factory | `"this program creates no environment"` |
| `create` of a name already online in the namespace, this environment's included | `"an environment of this name is online"` |
| `create` whose factory throws | `"the environment could not be created: …"` |
| an environment with `EnvironmentConfig::m_admin = false` | `"administration off"` |
| an answer larger than an envelope | `"too large"` |

A client that meets `"unknown operation"` for an action talks to an environment older than the actions: it can only
read.

## Who can read and act

A request has a role, given by the way it came; the role says what it may do:

| Role | May |
|---|---|
| `read` | `environment`, `agents`, `agent`, `types` |
| `act` | all the operations |
| `none` | nothing: every request is refused |

| A request that comes | Role by default | Set by |
|---|---|---|
| from the program: an agent of the environment, or its code through the functions of the environment, by the name `cam-admin` | `act` | (always) |
| from the machine: the same process or another process of the same user, through the loopback | `act` | `EnvironmentConfig::m_admin_rights.m_machine` |
| from the network (Zenoh, MQTT) | `read` | `EnvironmentConfig::m_admin_rights.m_network` |
| from an adapter, by the name `cam-admin` | `read` | the role given to `Environment::attach(adapter, role)` |

The machine acts by default because only its user reaches it: the processes of the machine meet in a folder of the
namespace, under `/tmp/cam-<uid>` on macOS and Linux, in the temporary folder of the user under Windows, or under
`CAM_LOCAL_DIR`. On macOS and Linux, that folder is closed to the other users (mode 700) and its parent is one they
cannot write in (`/tmp/cam-<uid>` is closed too; a parent given by `CAM_LOCAL_DIR` is checked, not changed): otherwise
the machine bus does not open, and the environment stays on the loopback of its process; `cam` and the console, which
have nothing else to join, say which folder is refused and why. Under Windows, the temporary folder of the user is closed
to the other users by the system. The network reads by default because anyone who joins
the namespace reaches it: acting from the network is opened on purpose, on a network where everyone who joins may act.
An adapter brings what its bus lets in (an MQTT topic, an HTTP port), so it reads unless it is attached with the role
`act`.

`environment` tells the role of the client (`"role"`), so a tool shows what it may do before it asks. A role does not tell
two people of the same network apart; that needs an identity the environment can check, not there yet.
`EnvironmentConfig::m_admin = false` turns the channel off for an environment, whatever the role; its saved states and
observables are then never shown.
