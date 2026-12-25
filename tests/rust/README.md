# The Rust tools against a C++ program

`rust.cam` builds two C++ programs, then runs `cargo test` on [`tools/`](../../tools/README.md), including the tests that
need them. It exists when cargo is found.

``` bash
ctest --preset debug-rust
```

| Test | What it needs |
|---|---|
| `rust.cam` | cargo |
| `rust.cam.zenoh` | a build with Zenoh |
| `rust.cam.mqtt` | a build with MQTT, and a broker (`CAM_MQTT_HOST`, `CAM_MQTT_PORT`) |

| File | What it holds |
|---|---|
| `admin_host.cpp` | `cam_admin_host`: a small system to read and drive; its options are at the top of the file |
| [`Wanderers`](../../Examples/17-wanderers/README.md) | built a second time here, as `cam_wanderers_host`, even without the examples |

By hand, from the root, once `debug` is built:

``` bash
CAM_ADMIN_HOST=build/debug/tests/rust/cam_admin_host CAM_WANDERERS_HOST=build/debug/tests/rust/cam_wanderers_host \
  cargo test --manifest-path tools/Cargo.toml --workspace -- --include-ignored --skip over_mqtt
```
