# The tools

Programs in Rust that join a running system, read it and act on it. They need no code in the agents.

| Folder | What it is |
|---|---|
| [`cam/`](cam/README.md) | `cam`, the command line |
| [`cam-console/`](cam-console/README.md) | `cam-console`, the window |
| [`cam-protocol/`](cam-protocol/README.md) | the library both are built on, for a tool of your own |
| [`theme/`](theme/README.md) | the colours and sizes of the windows |
| [`cam-wanderers`](../Examples/17-wanderers/cam-wanderers/README.md) | the window of the example 17, beside its C++ program |

![The console: the environments of a running system, their agents, and one agent in detail](../docs/images/console.png)

## Start

Rust 1.100 or later:

``` bash
cargo build --release --manifest-path tools/Cargo.toml
tools/target/release/cam env list
tools/target/release/cam-console
```

macOS, Linux and Windows (10, version 1803 or later). Under Linux, the windows need X11 or Wayland, and OpenGL, to run;
nothing more to build.

On one machine, the tools find the environments of the namespace `default` that asked for `Protocol::Loopback`
([docs/NETWORK.md](../docs/NETWORK.md#on-one-machine)). `-n <namespace>` reads
another one, `--url <url>` a system over [Zenoh or MQTT](../docs/NETWORK.md).

## How they work

They speak the protocol only: [docs/PROTOCOL.md](../docs/PROTOCOL.md) to join, [docs/ADMIN.md](../docs/ADMIN.md) to read and act.
A program in any language can do the same. They write the protobuf format by hand, as the C++ does, and the same vectors
test both.

## Test

``` bash
cargo test --manifest-path tools/Cargo.toml                  # without a C++ program nor a screen
cargo clippy --manifest-path tools/Cargo.toml --all-targets
ctest --preset debug-rust                                    # against C++ programs
```

The lints of `Cargo.toml` refuse a warning, unsafe code, and an error dropped in silence. `support/` holds what the tests of
several crates share.

## Dependencies

| Crate | Version | Why | Licence |
|---|---|---|---|
| `serde_json` | 1.0.157 | JSON | MIT or Apache-2.0 |
| `eframe`, `egui` | 0.36.2 | the windows, readable by a screen reader | MIT or Apache-2.0 |
| `winit` | 0.30.13 | the windows under Linux: Wayland | Apache-2.0 |
| `uds_windows` | 1.2.1 | local sockets under Windows | MIT |
| `zenoh` | 1.7.1 | Zenoh, the version of the C++ | EPL-2.0 or Apache-2.0 |
| `rumqttc` | 0.25.1 | MQTT | Apache-2.0 |
| `rustls`, `rustls-native-certs` | 0.23.47, 0.8.5 | TLS, with the certificates of the system | Apache-2.0 or ISC or MIT |
| `egui_kittest` | 0.36.2 | tests and captures only | MIT or Apache-2.0 |

What these crates bring is under permissive licences: MIT, Apache-2.0, BSD, Zlib, ISC, BSL-1.0, Unicode-3.0.
`self_cell` is taken under Apache-2.0, not GPL-2.0. The fonts of the console are under the SIL Open Font License 1.1 and
ISC ([their README](cam-console/assets/fonts/README.md)); those of egui, under the same and the Ubuntu Font Licence 1.0. The
whole list, with the triple of your machine:

``` bash
cargo tree --manifest-path tools/Cargo.toml -e normal --target <triple> --format "{p} {l}"
```
