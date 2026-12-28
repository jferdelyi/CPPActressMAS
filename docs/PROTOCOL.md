# The wire protocol (version 1.5)

What a program in another language speaks to join a namespace of CPPActressMAS. With the C++ or the Rust library, you need
none of it.

| To | Read |
|---|---|
| ask a system, from any language | [the envelope](#the-envelope), [addresses](#addresses-and-flows), [a client](#a-client), [requests](#requests) |
| host agents as well | [presence](#presence), [migration](#migration) |
| choose what carries it | [the machine bus](#the-machine-bus), [Zenoh](#zenoh), [MQTT](#mqtt) |
| read a system and act on it | [ADMIN.md](ADMIN.md) |

Two implementations, tested against the same vectors and against each other: C++ (`include/CPPActressMAS/transport/`,
`src/CPPActressMAS/transport/`) and Rust ([`tools/cam-protocol`](../tools/cam-protocol/README.md)).

## The envelope

Everything that travels is an envelope: a 4-byte header, then the envelope written by one codec.

| Byte | Value |
|---|---|
| 0 | magic `0xCA` |
| 1 | codec id: 1 compact, 2 protobuf (the default), 3 json |
| 2 | major version of the codec: 1 |
| 3 | reserved, 0 |

A namespace uses one codec (URL option `codec=`). The protobuf codec writes one `Envelope` message of
[`envelope.proto`](../include/CPPActressMAS/transport/codec/envelope.proto) in the proto3 wire format: defaults are omitted, a
nested message is always written, unknown fields are skipped, the last occurrence of a field wins. The C++ writes the
fields in their number order, except `sender_name` (24), written last; a decoder must not depend on the order.

- **Versions**: `version_major` is 1, another one is refused. A 1.5 decoder reads what 1.0 to 1.4 wrote.

  | `version_minor` | What it added |
  |---|---|
  | 1 | the name of the sender agent (`sender_name`) |
  | 2 | the kind of a [presence](#presence) |
  | 3 | the proof that an agent that moved has started, and how long its destination holds it ([migration](#migration)) |
  | 4 | the positions of a confirmation (`delivered`, same section) |
  | 5 | an agent moves without what it shows |

- **Limits**: a string at most 65535 bytes, a list at most 65535 items, an envelope at most 1 MiB by default.
- **Identifiers**: 1 to 128 printable ASCII characters, none of `/`, `+`, `#`, `*` nor a space. A namespace: 1 to 32
  characters among `a` to `z`, `0` to `9` and `-`.
- **Validation** after decoding:
  - the sender environment and the stream target are identifiers; the stream to all has no target;
  - a message has a sender agent, no typed payload, and what its target kind needs: an id, a name, or an environment id;
  - an offer has a transfer; an accept, reject, commit, abort or committed has a control;
  - a presence has a presence of a known kind, a directory event has an event, with valid identifiers.
- **Vectors**: in `tests/unit/vectors/envelope/<codec>/v1/`, a `.bin` and the `.json` of its fields for each. Decode each
  `.bin` to its `.json`, and encode it back to the same bytes. The protobuf ones were checked against `protoc`.
  `before_1_5/` holds the offers as they were written until 1.4: to read only.

## Addresses and flows

An envelope is published to an address: a kind, the namespace, a target.

| Kind | Byte | Key | Stream kind |
|---|---|---|---|
| EnvIn | 0 | `cam/v1/<ns>/env/<id>/in` | In: a message to one environment, a reply, the answers of a migration |
| EnvAgent | 1 | `cam/v1/<ns>/env/<id>/agent` | Agent: an incoming migration |
| EnvQuery | 2 | `cam/v1/<ns>/env/<id>/query` | Query |
| EnvPresence | 3 | `cam/v1/<ns>/env/<id>/presence` | Presence: a presence, a directory event |
| AllIn | 4 | `cam/v1/<ns>/all/in` | All: broadcast, name or fragment to every environment |
| NodePresence | 5 | `cam/v1/<ns>/node/<id>/presence` | Presence: the presence of a node |

The sender of an envelope fills its flow:

| Field | Value |
|---|---|
| `sender_environment` | its id |
| `epoch` | drawn at random when it starts, never 0: a restarted environment does not mix with the old one |
| `stream_kind`, `stream_target` | from the address; no target on the stream to all |
| `sequence` | counted from 1 for each address |

A receiver keeps each flow in order. It drops the duplicates, waits for a missing sequence a few turns or until its buffer is
full, then counts it lost (`cam env info -v` shows these counters).

**On a presence stream**, a presence fills the gap before it: it holds the whole state of its sender. One older than what was
delivered is dropped. A newcomer starts at the presence it is given.

## Presence

A member of the namespace, an environment or a [client](#a-client), announces itself with a `PRESENCE` envelope to its
EnvPresence address: its node, its id (`environment_id`), its name, the namespace, online, its kind, and its agents (id and
name, its adapters included).

- **When**: when it connects, when a new member appears, after a reconnection; and offline when it leaves.
- **Between two presences**, the agents that come and go are directory events (`DIRECTORY`) to the same address.
- **A presence replaces** the agents known there: one it no longer lists has left. An agent that moved is known by the member
  it arrived in.
- **A process keeps the last presence** of each member, with the events since, and gives it to a newcomer.
- **When a process is gone**, its peers make the presence of its node offline (`environment_id` = `node_id`): all its members
  are gone.

| Codec | The kind of a client | A presence without it |
|---|---|---|
| compact | one byte, 1, at the end of the presence; written only in a 1.2 envelope | an environment; a compact 1.1 decoder refuses a client presence (bytes left over) |
| protobuf | field 10 of `Presence`, 1; 0 (an environment) is omitted | an environment; a 1.1 decoder skips the field and reads a client as an environment |
| json | key `"kind": "client"`; absent for an environment | an environment; a 1.1 decoder ignores the key and reads a client as an environment |

A kind that no version knows is refused by the validation.

## Migration

An agent moves from its origin A to a destination B in four envelopes, and keeps its id:

| Step | Envelope | From, to | What it carries |
|---|---|---|---|
| 1 | `AGENT_OFFER` | A to the EnvAgent of B | a transfer: the type, the state, the messages the agent had not read yet |
| 2 | `AGENT_ACCEPT` or `AGENT_REJECT` | B to the EnvIn of A | a control; an acceptance announces in `hold_ms` how long B keeps the agent waiting (15 s by default) |
| 3 | `AGENT_COMMIT` | A to the EnvAgent of B | a control; sent again every second by default until the proof; since 1.4, the positions of A (below) |
| 4 | `AGENT_COMMITTED` | B to the EnvIn of A | a control: B started the agent; to a repeated commit, B answers again without starting it twice |

**Where the agent is meanwhile**

| Until | The agent | What is sent to it |
|---|---|---|
| the acceptance | is among the agents of A, in transit: it does not act | waits in its box |
| the proof | is kept apart in A: not counted, not listed, not found by name | by id, waits in its box; by name or to all, reaches it in B once started |
| after | runs in B | goes to B; A sends there what waited |

An offer of that agent, from B or from any other environment, is a proof too: only an agent started in B could leave it.

**When something fails**

| What happens | What A does | What B does |
|---|---|---|
| B refuses, or does not answer within the migration timeout of A (5 s by default) | keeps the agent; after a timeout, sends `AGENT_ABORT` | drops what it prepared |
| no commit reaches B within its hold, or B stops or disconnects before | takes the agent back, with every message that waited, without a new setup | sends `AGENT_REJECT`, with a reason that starts with `released:` |
| no proof nor release reaches A within the hold of B plus its own timeout | drops the agent, sends its messages to B, counts the move unconfirmed: the agent runs in B, or nowhere if B crashed | |
| A disconnects during that wait | sends a last commit, then the same | |
| a commit comes again after the end | | answers it again, for its hold plus its own timeout |

**When an environment stops**, it settles its moves before `stop()` returns. First as a destination: it starts the agents whose
commit is there, and releases the others. Then as an origin: it withdraws the offers not answered (`AGENT_ABORT`), and waits
for the proof or the release of each agent kept apart. Each one decides before it waits, so two environments that stop together
never wait for each other. One that ends when empty (`m_stop_if_empty`) waits the same way, and runs on if an agent comes back.

### The order of the messages

Messages keep their order within a flow only, a flow being one sender environment and one stream. A message that waited
in A reaches B from A after the proof; one sent to B directly by a third environment that already knows the new place
may arrive before it.

**A broadcast, or a send by name to the whole namespace, is not read twice.** It reaches A and B by two paths. The commit
therefore carries the positions of A (`delivered`): for each sender and epoch of a stream to all, A included, the last
sequence it had delivered at the acceptance. B gives the agent nothing at or before them. It keeps them for its hold plus its
migration timeout: a copy later than that is read again. The agent sees each stream as its last host did: what A delivered
before it arrived there does not reach it in B either.

### What each version writes

With a 1.2 peer, the exchange stays the one of 1.2: B announces a hold, and confirms, only to a 1.3 offer; A keeps the
agent apart and waits for the proof only after an acceptance that announces a hold. In 1.2, A removes the agent at the
acceptance, and B starts it at the commit: a commit lost, or B stopped in between, loses the agent.

| Codec | The hold of an acceptance | A control without it |
|---|---|---|
| compact | four bytes, low first, at the end of the control; written only in a 1.3 envelope, and not when 0 unless positions follow | 0; a compact 1.2 decoder refuses a control with a hold (bytes left over), which only a 1.3 offer receives |
| protobuf | field 5 of `AgentControl`, varint; 0 is omitted | 0; a 1.2 decoder skips the field |
| json | key `"hold_ms"`; absent when 0 | 0; a 1.2 decoder ignores the key |

`AGENT_COMMITTED` is kind 10; a 1.2 decoder refuses it as an unknown kind, and only a 1.3 origin receives it.

A sends its positions only to a destination whose acceptance is a 1.4 envelope; with a 1.3 destination, the commit is
the one of 1.3, and the agent may get in B a message of network scope it had in A.

| Codec | The positions of a commit | A control without them |
|---|---|---|
| compact | after the hold, as described below; written only in a 1.4 envelope, and not when empty | none; a compact 1.3 decoder refuses a control with positions (bytes left over), which only a 1.4 destination receives |
| protobuf | field 6 of `AgentControl`, repeated `StreamPosition` (`environment_id` 1, `epoch` 2, `sequence` 3) | none; a 1.3 decoder skips the field |
| json | key `"delivered"`: an array of objects with the keys `"environment_id"`, `"epoch"` and `"sequence"`; absent when empty | none; a 1.3 decoder ignores the key |

In `compact`, the hold is written on its four bytes even when 0. Then come the count of the positions on four bytes and, for
each, the environment id (a string), the epoch (four bytes) and the sequence (eight bytes), low first.

Until 1.4, a transfer also carried what the agent showed the others: a flag, then MessagePack bytes. A 1.5 offer has
neither: the agent shows itself again in B, from its state. A 1.5 decoder reads both in an older offer and leaves them.

| Codec | What the agent showed, until 1.4 | A 1.5 offer read by a 1.4 decoder |
|---|---|---|
| compact | after the queue, one byte (0 or 1), then a byte array | refused (bytes missing): the agent stays in A, after the migration timeout |
| protobuf | fields 8 and 9 of `AgentTransfer`, reserved since | read |
| json | keys `"uses_observables"` and `"observables"` | read |

## The machine bus

The processes of one machine that share a namespace, linked by Unix domain sockets (AF_UNIX, under Windows too):
the loopback of the machine, which an environment joins when it asks for it (`Protocol::Loopback`). No relay, no daemon.

- **Rendezvous folder**: `CAM_LOCAL_DIR/<namespace>` when the variable is set; otherwise `/tmp/cam-<user id>/<namespace>`
  (macOS, Linux) or `<temporary folder>/cam/<namespace>` (Windows). It is the user's alone (0700).
- **Socket**: `<the first 12 characters of the node id>.sock` in that folder. A process listens on it, then connects to
  every other socket there. A socket that refuses a connection and is older than two seconds was left by a dead process:
  it is removed.
- **Frame**: its length (4 bytes, little endian, what follows), the kind of its address (1 byte), the length of its
  target (2 bytes, little endian), the target, the payload (an encoded envelope). A frame longer than the largest
  envelope plus 1024 bytes, or whose target does not fit, ends the link.
- **Hello**: the first frame of a link, kind `0xFF`, the node id of its sender as target, no payload. Right after its
  hello, a process sends the presences it keeps (EnvPresence frames).
- **Delivery**: a process sends every frame to every link; each one keeps what concerns it: EnvIn, EnvAgent and EnvQuery
  to the member of the target, EnvPresence and AllIn to all its members.
- **Two links between the same processes** (both connected at once): the one opened by the process of the smaller node
  id stays, the other is closed.
- **End of a link**: the end of its process; its members are offline.

## Zenoh

`zenoh://host:port/<namespace>` (`transports/transport/zenoh/ZenohTransport.cpp`; Zenoh 1.7.1). A session in peer
mode by default (`?mode=client` for a client), linked to `tcp/host:port` (7447 by default), or listening
(`?listen=tcp/host:port`), or looking for the others by multicast (`?scouting=multicast`); several endpoints are
separated by commas. A session that names peers waits for its first link, at most its connect timeout: a peer that
nobody listens to is an error.

- **Encrypted**, with `tls/host:port` in place of `tcp/host:port`, when the program has the certificate of the authority, its own and its
  key. Both sides show theirs; the authority is checked, not the name. A program that has them never speaks in clear.
- **Without an address to listen on**, a peer listens on this machine only when all it connects to is there, everywhere
  otherwise.
- **Keys**: the keys of the addresses above, as they are; an envelope is the payload of a `put` (congestion control
  block, priority data). A process hears only the other processes (allowed origin: remote).
- **Subscriptions**: `cam/v1/<ns>/all/in` and `cam/v1/<ns>/env/*/presence`; and, for each of its members, its `in`
  and `agent` addresses.
- **Liveliness**: a token `cam/v1/<ns>/live/node/<node>` per process and `cam/v1/<ns>/live/node/<node>/env/<env>` per
  member; each process watches `cam/v1/<ns>/live/node/**` with the history, so a newcomer sees who is there.
- **Presence**: each member serves its presence on its `query` address, to a query with the parameters `what=presence`
  (complete, remote origin only); the reply is on the key of the query. A process asks it when the token of the member
  appears. A token that goes away makes its member offline; the token of a node, the whole node.

## MQTT

`mqtt://host:port/<namespace>` (1883 by default), or `mqtts://` with TLS (8883), MQTT 5
(`transports/transport/mqtt/MqttTransport.cpp`).

| Option of the URL | What it gives |
|---|---|
| `user`, `password` | the account |
| `ca` | the certificate of the authority that signed the broker; without it, those of the system |
| `cert`, `key` | a certificate of the client, with `ca` only |
| `verify=0` | no check of the broker: for a trial only |

- **A broker that cuts before its CONNACK**, as on a refused certificate, fails the connection at once.
- **Over TLS, SIGPIPE is ignored** for the whole process, unless the program has a handler of its own.
- **Topics**: the keys of the addresses; QoS 1. The client id is `cam-<namespace>-<node>`.
- **Subscriptions**, without the messages of the process itself (no local): `cam/v1/<ns>/all/in`,
  `cam/v1/<ns>/env/+/presence`, `cam/v1/<ns>/node/+/presence`; and, for each of its members, its own addresses.
- **Presence**: retained by the broker. A process publishes the presence of its node (a presence whose environment id is
  the node id) when it connects, and sets the same presence offline as its last will; each member publishes its presence
  retained. A member that leaves publishes its presence offline, not retained, then clears its retained presence (an
  empty retained message). An empty message is a cleared presence: it is skipped. The retained presence of a member whose
  node is offline is skipped. A broker that stops publishes the last will of every client (Mosquitto 2 does): each
  process sees the others leave, then come back when it reconnects and announces its presence again. Nothing crosses
  the network in between, so this says its real state, without a grace period.

## A client

A program without agents (`cam::Client` in C++, `cam` and the console in Rust). It joins as an environment does, at the same
addresses, with a node id and an id (UUID version 4), and announces itself with the kind client.

| A client | |
|---|---|
| may | make the [requests](#requests) that an environment declared, write by id to a public agent, and [administer](ADMIN.md) it as far as it allows |
| may not | write to a private agent, nor to any by name, fragment or broadcast: refused, and counted (`rejected`) |
| may, as an exception | answer by id an agent that wrote to one of its adapters first |
| is not | an environment: in no list, and an administration request or an agent sent to it is refused |

A program older than 1.2 reads a client as an environment without agents.

## Requests

What an environment declared with `answer` or `answer_by`, or an agent it opened with `make_public`. A request is a `Message` to the EnvIn address of the environment:

| Field | Value |
|---|---|
| `target_kind`, `target_id` | `Environment`, the id of the environment |
| `target_name` | the name of the request, else of a public agent; empty for the [administration](ADMIN.md) |
| `sender_agent` | where to answer: an id of 15 characters at most, new for each request |
| `content_encoding`, `content` | what it needs |
| `first_only` | true for an order: no answer is sent, not even a refusal |

The answer is a `Message` by id to `sender_agent`, at the EnvIn address of who asked. Its sender is `cam-environment`, with
the name of the environment, whichever private agent answered; a public agent signs its own.

A refusal has the `target_name` `cam-refused`, and says why in its content, such as `unknown destination` when nobody
answers that request.
