# The administration channel (cam-admin, version 1)

Every environment answers a channel that says what it is doing, and lets who may act on it. Most people never write to it:
[`cam` and the console](../tools/README.md) do. This page is for who writes a tool, in any language.

| You may | Operations |
|---|---|
| read | [`environment`](#environment), [`agents`](#agents), [`agent`](#agent), [`types`](#types) |
| act | [`pause`, `resume`, `step`](#pause-resume-step), [`add`](#add), [`remove`](#remove), [`move`](#move), [`send`](#send), [`create`](#create), [`stop`](#stop) |

By default, your user acts from this machine, and a network only reads: [who can read and act](#who-can-read-and-act).

## Ask it

**From a terminal**: `cam env info site`, `cam agent list site`, `cam env pause site`.

**From C++**, with a [client](CONCEPTS.md#clients), or from an environment with the same function. The other program is open
to this machine or to a network first ([NETWORK.md](NETWORK.md)):

``` cpp
const cam::Client l_client({.m_protocol = cam::Protocol::Loopback, .m_namespace = "site-lyon"});
for (const auto& l_info: l_client.environments()) {
	auto l_reply = l_client.ask_environment(l_info.m_id, cam::json{{"cam-admin", 1}, {"op", "agents"}}, std::chrono::seconds(2));
	if (const auto l_result = l_reply.get(); l_result) {
		std::cout << l_result.value()->as_json().dump() << std::endl;
	}
}
```

Over Zenoh or MQTT, call `cam::transports::enable_all()` first.

**From a bus**, REST or MQTT: a route of the adapter to the request `cam-admin` ([ADAPTERS.md](ADAPTERS.md#routes)).

**From another language**: join the namespace as a client ([PROTOCOL.md](PROTOCOL.md#a-client)), then send a message:

| Field of the envelope | Value |
|---|---|
| `kind`, `target_kind` | `Message`, `Environment` |
| `target_id` | the id of the environment, read in its presence |
| `target_name` | empty; a name would be [one of its own requests](PROTOCOL.md#requests) |
| `sender_agent` | where to answer: an id of 15 characters at most, new for each request |
| `sender_environment` | your id |
| `content_encoding`, `content` | the request: a JSON value in any encoding of the protocol, or a text that holds it |

The answer comes back from the agent id `cam-admin`, in the encoding of the request.

**When it answers.** Between two turns, while no agent runs: reading disturbs nothing, an action applies at once. Paused, an
environment still answers.

- **A client has no channel**: a request to one fails at once.
- **`cam-admin` is a reserved name**: no agent nor adapter takes it.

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

| Field | What it says |
|---|---|
| `mode` | `parallel`, `sequential` or `sequential_random` |
| `boundaries` | how many times it passed from a turn to the next, those without an agent included |
| `paused`, `role` | is it on hold; what you may do here |
| `statistics` | its counters on the network; empty when it joined none |

Of the moves, in `statistics`: `migrations_completed` counts the agents that left or came and started;
`migrations_failed`, those that stayed; `migrations_unconfirmed`, those that left without a proof that they started;
`stale_control`, the answers about a move already over ([PROTOCOL.md](PROTOCOL.md#migration)).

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

With `"observables": true`, each one also gives its `observables`, as `agent` does: one request for a tool that draws them
all.

```json
{"cam-admin": 1, "op": "agents", "observables": true}
```

```json
{"cam-admin": 1, "op": "agents", "agents": [
  {"id": "MmNKy9XnjAp6KcS", "name": "sensor-1", "type": "Sensor", "state": "alive", "observables": {"celsius": 20.5}}]}
```

### `agent`

```json
{"cam-admin": 1, "op": "agent", "id": "MmNKy9XnjAp6KcS"}
```

```json
{"cam-admin": 1, "op": "agent", "id": "MmNKy9XnjAp6KcS", "name": "sensor-1", "type": "Sensor", "state": "alive",
 "observables": {"celsius": 20.5}, "saved_state": {"celsius": 20.5}}
```

- **`observables`**: what the agent shows (`Agent::show`), for the types that have a `to_json()`; its `x` and `y` too, on a
  grid or a plane. A field that two types give is that of the first shown.
- **`saved_state`**: what its `save_state()` returns; `null`, with an `"error"`, when it throws.

### `types`

```json
{"cam-admin": 1, "op": "types"}
```

```json
{"cam-admin": 1, "op": "types", "types": ["Keeper", "Sensor"]}
```

The types that `add` can build, sorted: those of the program, within `EnvironmentConfig::m_accepted_agent_types` when there
is that list. What may arrive from a network is stricter ([CONCEPTS.md](CONCEPTS.md#agents-that-move)).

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

As the functions of the same names of `Environment`. On hold, it still answers, and takes the messages that come in. The turns
of several `step` add up; `resume` forgets those not played yet.

### `add`

```json
{"cam-admin": 1, "op": "add", "type": "Sensor", "name": "sensor-4", "saved_state": {"celsius": 19.0}}
```

```json
{"cam-admin": 1, "op": "add", "id": "Qx3vKd8LmN2pRtY", "name": "sensor-4", "type": "Sensor", "state": "alive"}
```

The agent is built with its name alone, then `saved_state`, when given, goes to its `load_state()`. Its `setup()` runs at the
next turn.

### `remove`

```json
{"cam-admin": 1, "op": "remove", "id": "MmNKy9XnjAp6KcS"}
```

```json
{"cam-admin": 1, "op": "remove", "id": "MmNKy9XnjAp6KcS"}
```

It stops at once.

### `move`

```json
{"cam-admin": 1, "op": "move", "id": "MmNKy9XnjAp6KcS", "to": "7d0c1d5e-3a7b-4a8e-9a43-2b1b8f6c7d10"}
```

```json
{"cam-admin": 1, "op": "move", "id": "MmNKy9XnjAp6KcS", "to": "7d0c1d5e-3a7b-4a8e-9a43-2b1b8f6c7d10"}
```

As if the agent called `move()`, even on hold. The answer says that it started, not that it arrived: the agent shows
`"transit"` here, then appears among the `agents` of `to`. Refused there, it stays.

### `send`

```json
{"cam-admin": 1, "op": "send", "id": "MmNKy9XnjAp6KcS", "content": "hello"}
```

```json
{"cam-admin": 1, "op": "send", "id": "MmNKy9XnjAp6KcS"}
```

The agent reads it at its next turn. A string is a text for it, any other value is JSON. Without the channel, no client writes
to an agent.

### `create`

```json
{"cam-admin": 1, "op": "create", "name": "zone-5"}
```

```json
{"cam-admin": 1, "op": "create", "name": "zone-5"}
```

The environment asked passes the name to the function its program gave to `Environment::set_environment_factory`, which builds
the new one, connects it and starts it. Without that function, it is refused.

### `stop`

```json
{"cam-admin": 1, "op": "stop"}
```

```json
{"cam-admin": 1, "op": "stop"}
```

The answer leaves, then `start()` returns in the program, which decides what comes next.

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

A request has the role of the way it came by:

| It comes from | Role by default | Set by |
|---|---|---|
| the program itself | `act` | (always) |
| this machine, the same user | `act` | `EnvironmentConfig::m_admin_rights.m_machine` |
| a network | `read` | `EnvironmentConfig::m_admin_rights.m_network` |
| an adapter | `read` | the role given to `Environment::attach(adapter, role)` |

`read` allows the four operations that read, `act` all of them, `none` nothing. The answer to `environment` gives yours, so that a
tool shows what it may do before it asks. `EnvironmentConfig::m_admin = false` turns the channel off for everyone.

- **On a machine**, the programs meet in a folder closed to the other users: `/tmp/cam-<user id>` on macOS and Linux, the
  temporary folder of the user under Windows, or the one that `CAM_LOCAL_DIR` names. If another user could write there, it is not
  used: `cam doctor` says why.
- **On a network**, whoever joins may read, saved states included. Open `act` only where you trust everyone who joins:
  with [certificates](CERTIFICATES.md), they are those you signed.
- **Two people of the same network** cannot be told apart.
