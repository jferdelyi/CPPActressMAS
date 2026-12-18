# cam-protocol

The protocol of CPPActressMAS for clients in Rust ([`docs/PROTOCOL.md`](../../docs/PROTOCOL.md)): what a program needs
to join a namespace on the loopback of the machine or a network, to read and act through the administration channel
([`docs/ADMIN.md`](../../docs/ADMIN.md)), and to send a message to an agent.

| File | Role |
|---|---|
| `src/lib.rs` | The modules; no unsafe code |
| `src/envelope.rs` | The envelope, its payloads (transfer, control, presence, directory event), its enums and their wire numbers, the validation of the C++ (`validate_envelope`), identifiers and namespaces |
| `src/protobuf.rs` | The protobuf codec (codec 2, the default): the 4-byte header, then the proto3 wire format written and read by hand, as `ProtobufCodec.cpp` does; the name of another codec from its id |
| `src/network.rs` | `Network`: the machine, Zenoh or MQTT, read from a URL as the C++ reads it (`zenoh://host:port/ns`, `mqtt://`, `mqtts://`, their options); `Link`, what the client asks of a network |
| `src/machine_bus.rs` | The machine bus (macOS, Linux, Windows): the rendezvous folder, one socket per process, the frames and the hello, the duplicate links, the sockets left by a dead process; `inspect` for `cam doctor` |
| `src/zenoh_link.rs` | The Zenoh link: a session in peer or client mode, the keys of the addresses, the liveliness tokens, the presence served and asked |
| `src/mqtt_link.rs` | The MQTT link: MQTT 5 through a broker, the presences retained, the last will of the node, TLS by rustls |
| `src/request.rs` | The requests of the administration channel, one function per operation (`environment`, `agents`, `agent`, `types`, `pause`, `resume`, `step`, `add`, `remove`, `move_agent`, `create`, `stop`), and `agents_observed`, the agents with their observables: the JSON that `AdminClient::ask` sends |
| `src/admin.rs` | `AdminClient`: joins a namespace on its network as a client (a member of the space, not an environment: protocol 1.2), learns the environments from their presences, leaving the clients out, asks one by id and waits for the answer of `cam-admin`, or several at once (`ask_all`); `send`, a message to an agent, as a text or JSON (`MessageContent`), outside the channel |
| `src/doctor.rs` | `examine`: the facts that `cam doctor` and the console check in a namespace (on the machine, the folder and the sockets; on a network, the network joined; then the links, the versions, the administration); `checks`: said in French or English |
| `src/action.rs` | The actions of the channel said in French or English, for `cam` and the console: what an action did (`done`, `sent`), why one was refused and what to do (`refusal`), the role of a client (`role`); `Aim`, the names an action is about |
| `src/lang.rs` | `Lang`, the language of the tools (English by default, French): a text in each, a noun agreed with its count, a text filled in order (`fill`) |
| `src/identity.rs` | Node ids, environment ids (UUID version 4), reply ids (15 characters), epochs |
| `src/error.rs` | `Error` and its kinds |
| `tests/vectors.rs` | The 15 protobuf vectors of `tests/unit/vectors/envelope/protobuf/v1/`: each one decodes to its JSON description and encodes back to the same bytes; the kind of a presence (a client, the environments written before 1.2), an unknown kind refused |
| `tests/host.rs` | The client against the C++ admin host (`CAM_ADMIN_HOST`, ignored without it): the environment, its agents, one agent, a host that starts later, the errors, a C++ client alone in its process (heard, listed nowhere, and listing no environment either); the same over Zenoh (`over_zenoh`) and over MQTT, with the last will of a host killed (`over_mqtt`); the host counts no rejected, lost nor duplicated envelope |
| `tests/zenoh.rs` | Two clients on Zenoh, without C++: one hears the other, which no list of environments shows, then sees it leave; a peer not reached; `doctor` on Zenoh |
| `tests/mqtt.rs` | Two clients on MQTT, through the broker of CAM_MQTT_HOST and CAM_MQTT_PORT (SKIP without it), heard and listed nowhere; a client that dies, seen gone through its last will; a broker not reached |

```rust
use cam_protocol::admin::{AdminClient, ClientConfig};
use cam_protocol::request;
use std::time::Duration;

let mut client = AdminClient::join(ClientConfig { namespace: "site-lyon".into(), ..ClientConfig::default() })?;
client.discover(Duration::from_millis(150), Duration::from_secs(2));
for environment in client.environments() {
    let agents = client.ask(&environment.id, &request::agents(), Duration::from_secs(2))?;
    println!("{} {}", environment.name, agents["agents"]);
}
client.leave();
```
In place of the loop, `ask_all` sends every request first, then waits for each answer, given in the order asked: the
environments answer at their own turn boundaries together, not one after the other.
```rust
let requests: Vec<_> = client.environments().into_iter().map(|environment| (environment.id, request::agents_observed())).collect();
for answer in client.ask_all(&requests, Duration::from_secs(2)) {
    println!("{}", answer?["agents"]);
}
```

Not yet: the codecs `compact` and `json`, contents in MessagePack or the other binary encodings, MQTT 3.1.1, a broker
whose certificate is not checked (`verify=0`): the URL says so.
