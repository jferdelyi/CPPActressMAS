# The wire protocol (version 1.5)

What a program in another language speaks to join a namespace of CPPActressMAS: the envelope, the addresses, the flows
and their sequences, the presence of a member of the space (an environment or a client), the machine bus that links the processes of one machine, and how
Zenoh and MQTT carry the same envelopes between machines. The administration channel rides on it
([`ADMIN.md`](ADMIN.md)). Two implementations: the C++ library
(`include/CPPActressMAS/transport/`, its sources in `src/CPPActressMAS/transport/`) and the Rust library of the tools
([`tools/cam-protocol`](../tools/cam-protocol/README.md)), tested against the same vectors and against each other.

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

- **Versions**: `version_major` 1 (another one is refused); `version_minor` 1 since the name of the sender agent
  (`sender_name`), 2 since the kind of a presence (`kind`, below), 3 since the proof that a migrated agent started
  (`AGENT_COMMITTED`) and the hold of an acceptance (`hold_ms`, both under Migration), 4 since the positions of a
  confirmation (`delivered`, under Migration), 5 since an agent moves without what it shows (under Migration). A 1.5
  decoder reads a 1.0 to 1.4 envelope.
- **Limits**: a string at most 65535 bytes, a list at most 65535 items, an envelope at most 1 MiB by default.
- **Identifiers**: 1 to 128 printable ASCII characters, none of `/`, `+`, `#`, `*` nor a space. A namespace: 1 to 32
  characters among `a` to `z`, `0` to `9` and `-`.
- **Validation** after decoding: the sender environment and the stream target are identifiers (no stream target on the
  all stream); a message has a sender agent and no typed payload, and an id, a name or an environment id according to
  its target kind; an offer carries a transfer, an accept, reject, commit, abort or committed a control, a presence a
  presence of a known kind, a directory event an event, each with valid identifiers.
- **Vectors**: `tests/unit/vectors/envelope/<codec>/v1/`, a `.bin` and the `.json` of its fields for each; the protobuf
  ones were checked against `protoc`. `before_1_5/` keeps the offers as they were written until 1.4, to read only. An implementation decodes each `.bin` to its `.json` and encodes it back to the same
  bytes.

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

The sender of an envelope fills its flow: `sender_environment`, `epoch` (random, never 0, drawn once per endpoint: the
sequences of a restarted environment never mix with the old ones), `stream_kind` from the kind of the address,
`stream_target` (the target of the address, empty on the all stream), and `sequence`, counted per address from 1.
A receiver keeps each flow, `(sender_environment, epoch, stream_kind, stream_target)`, in order: it counts duplicates,
waits for a missing sequence a few turns or until its reorder buffer is full, then counts it lost. The C++ counters are what `cam env info -v` shows.
On a presence stream, a presence ends the gap before it at once: it holds the whole state of its sender, so what is
missing before it is outdated, not lost (a newcomer starts the stream at the presence its broker retained, older than
the events it never saw); a presence older than what was delivered is dropped as a duplicate. A gap between directory
events alone is waited for and counted as on any stream.

## Presence

A member of the space, an environment or a client (below), announces itself with a `PRESENCE` envelope to its
EnvPresence address: its node, its id (`environment_id`), its name, the namespace, online, its agents (id and name, the
adapters and the agents that wait for its first turn included) and, since 1.2, its kind. It announces itself when it
connects, again when a new member appears (the newcomer learns it at once) or after a reconnection, and offline when it
leaves; the agents of an environment that come and go are directory events (`DIRECTORY` envelopes) to the same address.
A presence online replaces the agents its receiver located in that member: one it no longer lists has left (an agent
that moved is located by the member it arrived in, on its own stream, and stays there). A process keeps the last
presence of each member, with the directory events since folded in (its agents, and the sequence of the last event), and
gives them to a newcomer, which continues each stream from the next event. When a process is gone, its peers make the
presence of its node offline (`environment_id` = `node_id`): every member it hosted is gone.

| Codec | The kind of a client | A presence without it |
|---|---|---|
| compact | one byte, 1, at the end of the presence; written only in a 1.2 envelope | an environment; a compact 1.1 decoder refuses a client presence (bytes left over) |
| protobuf | field 10 of `Presence`, 1; 0 (an environment) is omitted | an environment; a 1.1 decoder skips the field and reads a client as an environment |
| json | key `"kind": "client"`; absent for an environment | an environment; a 1.1 decoder ignores the key and reads a client as an environment |

A kind that no version knows is refused by the validation.

## Migration

An agent moves from its origin A to a destination B in four envelopes; the agent keeps its id. During the offer, the
agent stays among the agents of A, in transit: it does not act, and what is sent to it waits in its mailbox. From the
acceptance to the proof that B started it, A keeps it apart: it is neither counted, nor listed, nor found by name in
A, and runs nowhere; a message that A receives for its id, from one of its agents or from another environment, waits in
its mailbox. A broadcast or a send by name made meanwhile does not reach it in A: it reaches the agent in B once B
started it.

| Step | Envelope | From, to | What it carries |
|---|---|---|---|
| 1 | `AGENT_OFFER` | A to the EnvAgent of B | a transfer: the type, the state, the messages the agent had not read yet |
| 2 | `AGENT_ACCEPT` or `AGENT_REJECT` | B to the EnvIn of A | a control; an acceptance announces in `hold_ms` how long B keeps the agent waiting (15 s by default) |
| 3 | `AGENT_COMMIT` | A to the EnvAgent of B | a control; sent again every second by default until the proof; since 1.4, the positions of A (below) |
| 4 | `AGENT_COMMITTED` | B to the EnvIn of A | a control: B started the agent; to a repeated commit, B answers again without starting it twice |

At the proof, A drops the agent it kept apart, locates it in B and sends B the messages that waited for it; it counts
the migration completed. An offer of that agent is a proof too, from B or from any other environment: only an agent
started in B could leave it. B answers a commit repeated after the end of the transfer as it answered the first one,
for its hold plus its own migration timeout.

- **B releases the agent** when no commit arrives within its hold, when it stops and when it disconnects: it sends
  `AGENT_REJECT` with a reason that starts with `released:`, and A gives the agent back its place among its agents, as
  after a refusal, with every message that waited: those the offer carried first, then those received since. Its setup
  does not run again.
- **A gives up** when no proof nor release arrives within the hold B announced plus its own migration timeout (5 s by
  default): it drops the agent, sends its waiting messages to B, and counts the migration unconfirmed (the agent runs
  in B, or nowhere if B crashed, its messages lost with it). When A disconnects during that wait, it sends a last
  commit, then does the same.
- **A refusal, or no answer to the offer** within the migration timeout of A: A keeps the agent (on a timeout, it sends
  `AGENT_ABORT`, and B drops what it prepared).
- **A stop** settles the moves under way before `stop()` returns. As a destination, the environment reads what arrived,
  starts the agents whose commit is there and releases the others; then, as an origin, it withdraws the offers not
  answered yet (`AGENT_ABORT`, the agent stays) and waits for the proof or the release of each agent it keeps apart, up
  to the deadline above, without a turn; an offer that comes meanwhile is refused. Each destination decides before it
  waits, so environments that stop together never wait for each other. An environment that ends when empty
  (`EnvironmentConfig::m_stop_if_empty`) waits the same for an agent it keeps apart: it ends at the proof, and runs on
  if the agent comes back.

Messages keep their order within a flow only, a flow being one sender environment and one stream. A message that waited
in A reaches B from A after the proof; one sent to B directly by a third environment that already knows the new place
may arrive before it.

A message of network scope (a broadcast, a send by name or by fragment to the whole space) reaches A and B on the
stream to all of its sender, each copy on its own path. Since 1.4, the commit carries the positions of A (`delivered`):
for each sender and epoch of a stream to all, A itself included, the last sequence A had delivered when the agent left
its agents, at the acceptance. Once B started the agent, it does not give it a message of network scope at or before
those positions: the agent had it in A already, in its mailbox if it came during the offer. B keeps the positions for
its hold plus its migration timeout; a copy delayed beyond reaches the agent again. The agent sees each stream as its
last host saw it: a message A had delivered before the agent arrived there, or while it travelled, does not reach it in
B either.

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

`mqtt://host:port/<namespace>` (1883 by default) and `mqtts://` with TLS (8883), MQTT 5
(`transports/transport/mqtt/MqttTransport.cpp`). URL options: `user`, `password`, `ca` (the certificate of the
authority, otherwise those of the system, the default ones of OpenSSL), `cert` and `key` (a client certificate,
only with `ca`), `verify=0` (no check of the certificate of the broker). A broker that cuts the connection before its
CONNACK, as on a refused certificate, fails the connection at once with the error of the library. Over TLS, the
transport makes SIGPIPE ignored for the process when its action is still the default, a handler of the application
stays: OpenSSL answers the closing alert of the broker on a socket that libmosquitto shut for writing after the
DISCONNECT.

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

A program that hosts no agent (`cam::Client` in C++, `cam` and the console in Rust) is a client: a member of the space,
not an environment. It joins on the machine bus, Zenoh or MQTT alike, at the same addresses as an environment: a node id
and an id (UUID version 4), its presence announced online with the kind client, then offline when it leaves. The
presence of a C++ client lists its adapters, so that agents answer them; that of the Rust tools lists nothing. A client
sends a request to an environment by id ([`ADMIN.md`](ADMIN.md)), or to an agent, with a reply id of its own as sender
agent, and the answer comes back to its EnvIn address.

No list of environments shows a client, and nothing goes to it as to an environment: the C++ library ends at once, with
UnknownDestination, a request of the administration channel or a migration aimed at a client, and a client counts as
rejected, with no answer, what reaches it anyway (an offer of an agent, a request of the channel). A program written
before 1.2 reads a client as an environment with no agent: a request it sends there waits until its timeout.
