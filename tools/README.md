# The tools of CPPActressMAS, in Rust

A Cargo workspace: the protocol of CPPActressMAS for clients in Rust, and the programs built on it. They speak the
protocol only ([`docs/PROTOCOL.md`](../docs/PROTOCOL.md), [`docs/ADMIN.md`](../docs/ADMIN.md)), so the same tools will
administer the C++ library and, later, a core in Rust.

| Folder | Role |
|---|---|
| [`cam-protocol/`](cam-protocol/README.md) | The library: the envelope and its protobuf codec, the networks (the machine bus, Zenoh, MQTT) read from a URL, the requests and a client of the administration channel, the checks of `doctor` |
| [`cam/`](cam/README.md) | `cam`, the command line: `cam env list`, `cam agent list <env>`, `cam env pause <env>`, `cam agent move <env> <agent> <destination>`, `cam msg send <env> <agent> <content>`, `cam doctor`... |
| [`cam-console/`](cam-console/README.md) | `cam-console`, the console: a window with the overview of a namespace, its environments, its agents, the checks of `doctor`; it pauses an environment, plays its turns, adds, moves and removes an agent, sends it a message |
| [`theme/`](theme/README.md) | The tokens of the art direction, the single source of the colours and measures of the interfaces |
| [`../Examples/17-wanderers/cam-wanderers/`](../Examples/17-wanderers/README.md) | `cam-wanderers`, the window of the wanderers example, a member of this workspace that lives beside its C++ host: the agents of a running system drawn in their environments, moved from one to another by drag and drop |

| File | Role |
|---|---|
| `Cargo.toml` | The workspace: its members (the window of the wanderers included, from `Examples/17-wanderers/`), the dependencies they share (`serde_json`, and its own crates), its lints (warnings and clippy denied, no unsafe code, no error dropped in silence: an `expect` with its reason sets one apart) |
| `support/` | What the tests and the examples of several crates share, included by path: the temporary folder, closed to the other users, that removes itself |
| `Cargo.lock` | The exact versions, for every platform: it also names crates that are built only on another platform, or declared under a condition never true (`serde`, `syn`...) |

## Build and test

Rust 1.100 or later (edition 2024). The build goes to `tools/target/`, ignored by git; the tests that CTest runs use it too.
``` bash
cargo build --release --manifest-path tools/Cargo.toml     # tools/target/release/cam, cam-console and cam-wanderers
cargo clippy --manifest-path tools/Cargo.toml --all-targets
cargo test --manifest-path tools/Cargo.toml                # the tests that need no C++ environment nor screen
```
The tests against a C++ environment run through CTest, label `rust` ([`tests/rust/`](../tests/rust/README.md)), which
builds their C++ host first.

## Dependencies

| Crate | Version | Why | Licence |
|---|---|---|---|
| `serde_json` | 1.0.157 | the JSON values of the administration channel; `std` only, no derive macros | MIT or Apache-2.0 |
| `itoa`, `memchr`, `serde_core`, `zmij` | those of `Cargo.lock` | the dependencies of `serde_json` | MIT or Apache-2.0; `memchr`: MIT or Unlicense; `zmij`: MIT |
| `eframe`, `egui` | 0.36.2 | the windows of `cam-console` and `cam-wanderers`: OpenGL (glow), AccessKit, the settings kept, X11 and Wayland | MIT or Apache-2.0 |
| `winit` | 0.30.13 | under Linux only, its own features that eframe leaves out: the title bar drawn under Wayland, libwayland loaded at run time | Apache-2.0 |
| `uds_windows` | 1.2.1 | under Windows only: the Unix domain sockets of the machine bus | MIT |
| `zenoh` | 1.7.1 | a namespace reached through Zenoh, the version of the zenoh-c of the C++; TCP only | EPL-2.0 or Apache-2.0 |
| `rumqttc` | 0.25.1 | a namespace reached through an MQTT 5 broker | Apache-2.0 |
| `rustls`, `rustls-native-certs` | 0.23.47, 0.8.5 | the TLS of `mqtts://`: the ring provider, the certificates of the system | Apache-2.0 or ISC or MIT |
| `egui_kittest` | 0.36.2 | the tests of the windows and the examples of the captures only (with wgpu): never in a binary | MIT or Apache-2.0 |

The crates under eframe, zenoh and rumqttc are many (counted at each release in the list of licences), all
under permissive licences: MIT, Apache-2.0, BSD, Zlib, ISC, BSL-1.0, Unicode-3.0; `self_cell` is taken under
Apache-2.0 (its other choice is GPL-2.0). The fonts egui embeds as a fallback are under the SIL Open Font License 1.1 and
the Ubuntu Font Licence 1.0, those of the console under the SIL Open Font License 1.1 and ISC
([`cam-console/assets/fonts/`](cam-console/assets/fonts/README.md)). `cargo tree -e normal --target <triple> --format
"{p} {l}"` lists them.

The protobuf codec and the command lines are written by hand, as the C++ writes its own protobuf: the same vectors test
both.

## Platforms

macOS, Linux and Windows (10 version 1803 or later). The machine bus uses Unix domain sockets on all three, as the C++
does; the standard library of Rust has them under Unix only, `uds_windows` brings them under Windows. Under Linux, the
console and the wanderers need X11 or Wayland and OpenGL at run time, nothing to build them: their libraries are loaded when
they start.
