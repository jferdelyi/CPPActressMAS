# The tools of CPPActressMAS, in Rust

A Cargo workspace: the protocol of CPPActressMAS for clients in Rust, and the programs built on it. They speak the
protocol only ([`docs/PROTOCOL.md`](../docs/PROTOCOL.md), [`docs/ADMIN.md`](../docs/ADMIN.md)), so the same tools will
administer the C++ library and, later, a core in Rust.

| Folder | Role |
|---|---|
| [`cam-protocol/`](cam-protocol/README.md) | The library: the envelope and its protobuf codec, the machine bus, a client of the administration channel |
| [`cam/`](cam/README.md) | `cam`, the command line: `cam env list`, `cam agent list <env>`, `cam doctor`... |

| File | Role |
|---|---|
| `Cargo.toml` | The workspace: its members, its one dependency (`serde_json`), its lints (warnings and clippy denied, no unsafe code) |
| `Cargo.lock` | The exact versions; it also names crates that `serde_json` declares under a condition never true (`serde`, `syn`...), never built |

## Build and test

Rust 1.100 or later (edition 2024). The build goes to `tools/target/`, ignored by git.
``` bash
cargo build --release --manifest-path tools/Cargo.toml     # tools/target/release/cam
cargo clippy --manifest-path tools/Cargo.toml --all-targets
cargo test --manifest-path tools/Cargo.toml                # the tests that need no C++ environment
```
The tests against a C++ environment run through CTest, label `rust` ([`tests/rust/`](../tests/rust/README.md)), which
builds their C++ host first.

## Dependencies

| Crate | Version | Why | Licence |
|---|---|---|---|
| `serde_json` | 1.0.151 | the JSON values of the administration channel; `std` only, no derive macros | MIT or Apache-2.0 |
| `itoa`, `memchr`, `serde_core`, `zmij` | those of `Cargo.lock` | the dependencies of `serde_json` | MIT or Apache-2.0; `memchr`: MIT or Unlicense; `zmij`: MIT |

The protobuf codec and the command line are written by hand, as the C++ writes its own protobuf: the same vectors test
both.

## Platforms

macOS and Linux. Under Windows the workspace builds, but `cam` says that the loopback of the machine is not supported
there yet: the standard library of Rust has no Unix domain socket under Windows.
