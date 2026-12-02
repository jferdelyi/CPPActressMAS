# The administration channel (cam-admin, version 1)

The administration channel lets a tool look at a running multi-agent system without writing code: the environments of
a namespace, their agents, and one agent with its observables and its saved state. Version 1 only reads. It is part of
the protocol of CPPActressMAS, so a client in any language (the `cam` command line and the console, in Rust) speaks it
with nothing but envelopes and JSON values.

## How a request travels

A request is an ordinary message of the protocol, addressed to an environment instead of an agent:

| Envelope field | Value |
|---|---|
| `kind` | `Message` |
| `target_kind` | `Environment` |
| `target_id` | the id of the environment asked |
| `sender_agent` | a reply address of the client: an agent id (at most 15 characters) that no agent has, new for each request |
| `sender_environment` | the environment of the client |
| `content_encoding`, `content` | the request, a JSON value (see Encodings) |

The environment answers at its next turn boundary, while none of its agents runs, so reading never disturbs the
simulation. The answer is a message by id from the agent id `cam-admin` to the reply address, sent back to the
environment the request came from. A client knows an environment from its presence (the list of the environments of
the namespace); a request to an unknown environment is not sent.

**From inside the environment, by its name.** The service also answers a message sent to its name, `cam-admin`, from its
own environment: an adapter reaches it with a route to that name and the payload alone ([`ADAPTERS.md`](ADAPTERS.md)), so
any bus (MQTT, HTTP) exposes it without code of its own. The request is the same JSON value (or a JSON text, answered
with a text), answered at the next turn boundary to its sender. The name is reserved: no agent nor adapter takes it (an
agent of that name is refused when added or when it arrives by migration). A fragment of the name, a broadcast, or the
name sent from another environment never reaches the service: from elsewhere, a request is addressed to the id of the
environment.

From a terminal, `cam` does all of this (`cam env info site`, `cam agent list site`, `cam agent info site sensor-1`:
[`tools/cam`](../tools/cam/README.md)); the envelopes, the flows and the machine bus under a request are in
[`PROTOCOL.md`](PROTOCOL.md). From C++, `Environment::ask_environment(id, request, timeout)` and
`cam::Client::ask_environment` do all of this and give the answer as a `std::future`. A client that hosts no agent is a `cam::Client`:

``` cpp
const cam::Client l_client({.m_protocol = cam::Protocol::Zenoh, .m_namespace = "site-lyon"});
for (const auto& l_info: l_client.environments()) {
	auto l_reply = l_client.ask_environment(l_info.m_id, json{{"cam-admin", 1}, {"op", "agents"}}, std::chrono::seconds(2));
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
 "statistics": {"sent": 12, "received": 9, "delivered": 9, "duplicates": 0, "out_of_order": 0, "lost": 0,
                "rejected": 0, "inbox_overflow": 0, "outbox_overflow": 0, "forwarded": 0,
                "unknown_destination": 0, "migrations_completed": 0}}
```

`mode` is `parallel`, `sequential` or `sequential_random`; `boundaries` counts the turn boundaries seen so far;
`statistics` are those of its transport (empty on the loopback joined without configuration).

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

### `agent`

```json
{"cam-admin": 1, "op": "agent", "id": "MmNKy9XnjAp6KcS"}
```

```json
{"cam-admin": 1, "op": "agent", "id": "MmNKy9XnjAp6KcS", "name": "sensor-1", "type": "Sensor", "state": "alive",
 "observables": {"celsius": 20.5}, "saved_state": {"celsius": 20.5}}
```

`observables` are those the agent published; `saved_state` is what its `save_state()` returns (`null`, with an
`"error"`, when it throws).

### Errors

| Request | Answer |
|---|---|
| not a JSON object | `{"cam-admin": 1, "error": "a request is a JSON object"}` |
| no `cam-admin` | `{"cam-admin": 1, "error": "no \"cam-admin\" version"}` |
| another version | `{"cam-admin": 1, "error": "version 2 unknown, this environment speaks version 1"}` |
| no `op`, or an unknown one | `{"cam-admin": 1, "error": "no \"op\""}`, `{"cam-admin": 1, "op": "pause", "error": "unknown operation pause"}` |
| `agent` without `id`, or an unknown one | `"no agent \"id\""`, `"unknown agent"` |
| an environment with `EnvironmentConfig::m_admin = false` | `"administration off"` |
| an answer larger than an envelope | `"too large"` |

## Who can read

Version 1 has no rights: any client of the namespace reads what an environment answers, as any client of the namespace
can already send messages to its agents. `EnvironmentConfig::m_admin = false` turns the channel off for an environment;
its saved states and observables are then never shown. Actions (pause, a turn, freeze, move) and rights come later.
