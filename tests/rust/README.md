# Tests of the Rust tools against a C++ environment

Label `rust`, one test: `rust.cam` runs `cargo test` on the workspace of [`tools/`](../../tools/README.md), including the
tests that need a C++ environment, with the hosts built here. Added when cargo is found, under Windows too (the
hosts are built even without cargo, so their warnings count).

| File | Role |
|---|---|
| `admin_host.cpp` | `cam_admin_host <namespace> [zenoh <port> \| mqtt <host> <port>] [client \| labo]`: an environment "site" of three sensors on the loopback of the machine, on Zenoh (the peer that listens on 127.0.0.1:<port>) or on an MQTT broker, that runs until its standard input closes; it prints `ready <id>` once connected, then the other environments it lists (`others <n> <names>`) and the counters of its endpoint (received, rejected, lost, duplicates, out of order), so that a test sees whether the Rust client sent anything wrong or was taken for an environment. With `client`, a client "desk" alone in its process takes the place of the environment: `ready <id>`, then the environments it lists. With `labo`, for the actions of the tools: the agent type `Display` registered (built from its name, it keeps the last message it received, a text or JSON, as its observable `last` and its state), a display `display-1` in "site", and a second environment "labo" in the same process, on the same network |
| `../../Examples/17-wanderers/main.cpp` | Built a second time here as `cam_wanderers_host`, even without `-DBUILD_EXAMPLES=ON`: the host of the wanderers example, four environments `zone-1` to `zone-4` of three wanderers each, that runs until its standard input closes, then prints the wanderers of each zone and the counters of its transport ([`Examples/17-wanderers`](../../Examples/17-wanderers/README.md)) |
| `CMakeLists.txt` | The hosts and the tests: `rust.cam`; `rust.cam.zenoh` (the tests named `over_zenoh`) when the host is built with Zenoh; `rust.cam.mqtt` (`over_mqtt`) when it is built with MQTT, skipped without a broker (`CAM_MQTT_HOST`, `CAM_MQTT_PORT`). `CAM_ADMIN_HOST` and `CAM_WANDERERS_HOST` name the hosts, cargo builds in `tools/target`, which the presets share, or in the folder `CARGO_TARGET_DIR` names |

By hand, from the root of the repository, after a build of the `debug` preset:
``` bash
CAM_ADMIN_HOST=build/debug/tests/rust/cam_admin_host CAM_WANDERERS_HOST=build/debug/tests/rust/cam_wanderers_host cargo test --manifest-path tools/Cargo.toml --workspace -- --include-ignored --skip over_mqtt
```
The MQTT ones need a broker, as the MQTT tests of the C++ ([`tests/README.md`](../README.md)):
`CAM_MQTT_HOST=127.0.0.1 CAM_MQTT_PORT=18831 ctest --preset debug-rust`.
A plain `cargo test` runs the tests that need no host and ignores the others. The tests of the console drive its window
without a screen; its captures are drawn by hand, the host given to draw it too:
``` bash
cargo run --manifest-path tools/Cargo.toml -p cam-console --example captures -- <folder> build/debug/tests/rust/cam_admin_host zenoh
```
