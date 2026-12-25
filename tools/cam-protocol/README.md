# cam-protocol

The library for a tool of your own in Rust: join a namespace, on this machine or over a network, read the environments
and act on them.

``` rust
use cam_protocol::admin::{AdminClient, ClientConfig};
use cam_protocol::request;
use std::time::Duration;

let mut client = AdminClient::join(ClientConfig { namespace: "my-simulation".into(), ..ClientConfig::default() })?;
client.discover(Duration::from_millis(150), Duration::from_secs(2));
for environment in client.environments() {
    let agents = client.ask(&environment.id, &request::agents(), Duration::from_secs(2))?;
    println!("{} {}", environment.name, agents["agents"]);
}
client.leave();
```

`ask_all` asks several environments at once: each answers at its own turn, so it is faster than one after the other.

## Files

| File | What it holds |
|---|---|
| `src/admin.rs` | `AdminClient`: joins, lists the environments, asks, sends a message |
| `src/request.rs` | the requests, one function each |
| `src/action.rs` | what an action did, or why it was refused, in words |
| `src/doctor.rs` | the checks of `cam doctor` |
| `src/network.rs` | reads a URL, as the C++ does |
| `src/link.rs` | what the three networks share |
| `src/machine_bus.rs`, `zenoh_link.rs`, `mqtt_link.rs` | the programs of this machine, Zenoh, MQTT |
| `src/envelope.rs`, `protobuf.rs` | what travels, and its bytes |
| `src/identity.rs`, `lang.rs`, `error.rs` | identifiers, languages, errors |

The tests replay the vectors of the C++ (`tests/vectors.rs`), run against a C++ program (`tests/host.rs`), and link two
clients over Zenoh and MQTT.

The protocol itself: [docs/PROTOCOL.md](../../docs/PROTOCOL.md) and [docs/ADMIN.md](../../docs/ADMIN.md).

## Not yet

The codecs `compact` and `json`, MQTT 3.1.1, and a broker whose certificate is not checked: a URL that asks for one is
refused, and says why. The contents in MessagePack or another binary encoding are not read either.
