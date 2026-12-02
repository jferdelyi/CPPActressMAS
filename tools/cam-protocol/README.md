# cam-protocol

The protocol of CPPActressMAS for clients in Rust ([`docs/PROTOCOL.md`](../../docs/PROTOCOL.md)): what a program needs
to join a namespace on the loopback of the machine and to read the administration channel
([`docs/ADMIN.md`](../../docs/ADMIN.md)).

| File | Role |
|---|---|
| `src/lib.rs` | The modules; no unsafe code |
| `src/envelope.rs` | The envelope, its payloads (transfer, control, presence, directory event), its enums and their wire numbers, the validation of the C++ (`validate_envelope`), identifiers and namespaces |
| `src/protobuf.rs` | The protobuf codec (codec 2, the default): the 4-byte header, then the proto3 wire format written and read by hand, as `ProtobufCodec.cpp` does; the name of another codec from its id |
| `src/machine_bus.rs` | The machine bus (Unix only): the rendezvous folder, one socket per process, the frames and the hello, the duplicate links, the sockets left by a dead process; `inspect` for `cam doctor` |
| `src/admin.rs` | `AdminClient` (Unix only): joins a namespace as an environment with no agent, learns the environments from their presences, asks one by id and waits for the answer of `cam-admin` |
| `src/doctor.rs` | `examine`: the facts that `cam doctor` and the console check in a namespace (folder, sockets, links, versions, administration); `checks`: the five checks, said in French or English |
| `src/lang.rs` | `Lang`, the language of the tools (French by default, English): a text in each, a noun agreed with its count |
| `src/identity.rs` | Node ids, environment ids (UUID version 4), reply ids (15 characters), epochs |
| `src/error.rs` | `Error` and its kinds |
| `tests/vectors.rs` | The 12 protobuf vectors of `tests/unit/vectors/envelope/protobuf/v1/`: each one decodes to its JSON description and encodes back to the same bytes |
| `tests/host.rs` | The client against the C++ admin host (`CAM_ADMIN_HOST`, ignored without it): the environment, its agents, one agent, a host that starts later, the errors; the host counts no rejected, lost nor duplicated envelope |

```rust
use cam_protocol::admin::{AdminClient, ClientConfig};
use std::time::Duration;

let mut client = AdminClient::join(ClientConfig { namespace: "site-lyon".into(), ..ClientConfig::default() })?;
client.discover(Duration::from_millis(150), Duration::from_secs(2));
for environment in client.environments() {
    let agents = client.ask(&environment.id, &serde_json::json!({"cam-admin": 1, "op": "agents"}), Duration::from_secs(2))?;
    println!("{} {}", environment.name, agents["agents"]);
}
client.leave();
```

Not yet: the codecs `compact` and `json`, contents in MessagePack or the other binary encodings, Zenoh and MQTT.
