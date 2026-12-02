# Tests of the Rust tools against a C++ environment

Label `rust`, one test: `rust.cam` runs `cargo test` on the workspace of [`tools/`](../../tools/README.md), including the
tests that need a C++ environment, with the admin host built here. Added when cargo is found; not under Windows, where
the machine bus of the Rust tools does not run yet (the host is still built elsewhere, so its warnings count).

| File | Role |
|---|---|
| `admin_host.cpp` | `cam_admin_host <namespace>`: an environment "site" of three sensors on the loopback of the machine, that runs until its standard input closes; it prints `ready <id>` once connected, then the counters of its endpoint (received, rejected, lost, duplicates, out of order), so that a test sees whether the Rust client sent anything wrong |
| `CMakeLists.txt` | The host and the test: `CAM_ADMIN_HOST` names the host, `CARGO_TARGET_DIR` gives each build of the project its own cargo folder |

By hand, from the root of the repository, after a build of the `debug` preset:
``` bash
CAM_ADMIN_HOST=build/debug/tests/rust/cam_admin_host cargo test --manifest-path tools/Cargo.toml -- --include-ignored
```
A plain `cargo test` runs the tests that need no host and ignores the others. The tests of the console drive its window
without a screen; its captures are drawn by hand, the host given to draw it too:
``` bash
cargo run --manifest-path tools/Cargo.toml -p cam-console --example captures -- <folder> build/debug/tests/rust/cam_admin_host
```
