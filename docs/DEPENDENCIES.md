# Dependencies and licences

CPPActressMAS is under the Eclipse Public License 2.0 ([LICENSE](../LICENSE)). Every file is, unless the file, the README
of its folder or this page says otherwise. The source files say so at their top (`SPDX-License-Identifier: EPL-2.0`).

## In your program

| Library | Version | When | Licence |
|---|---|---|---|
| [nlohmann/json](https://github.com/nlohmann/json) | 3.12.0 | always | MIT |
| [ordered-map](https://github.com/Tessil/ordered-map) | 1.2.0 | always | MIT |
| [libmosquitto](https://github.com/eclipse-mosquitto/mosquitto) | 2.1.4 | `CAM_TRANSPORT_MQTT` | EPL-2.0 or EDL-1.0 (BSD-3-Clause) |
| [cJSON](https://github.com/DaveGamble/cJSON) | 1.7.19 | `CAM_TRANSPORT_MQTT` | MIT |
| OpenSSL | 3 or 4 | `CAM_TRANSPORT_MQTT`, `CAM_ADAPTER_REST_TLS` | Apache-2.0 |
| [zenoh-c](https://github.com/eclipse-zenoh/zenoh-c), [zenoh-cpp](https://github.com/eclipse-zenoh/zenoh-cpp) | 1.7.1 exactly | `CAM_TRANSPORT_ZENOH` | EPL-2.0 or Apache-2.0 |
| [cpp-httplib](https://github.com/yhirose/cpp-httplib) | 0.71.0 | `CAM_ADAPTER_REST` | MIT |
| [mimalloc](https://github.com/microsoft/mimalloc) | 3.7.2 | a program linked to `CPPActressMAS_mimalloc` (`CAM_MIMALLOC`) | MIT |

The first two are git submodules. OpenSSL and Zenoh come from the system. CMake fetches the others.

## In the examples and the tests

| Library | Version | Used by | Licence |
|---|---|---|---|
| [raylib](https://github.com/raysan5/raylib) | 6.2 | the examples with a window | zlib; the code it embeds: zlib, MIT, MIT-0, public domain or Apache-2.0 |
| [raygui](https://github.com/raysan5/raygui) | 5.0 | their buttons | zlib |
| [doctest](https://github.com/doctest/doctest) | 2.5.3 | the tests (submodule) | MIT |

The MQTT tests use a Mosquitto 2 broker. The .NET SDK, in a container, produces the outputs of the C# originals. Neither
is ever linked.

## In the Rust tools

The exact versions are in [`tools/Cargo.lock`](../tools/Cargo.lock).

| Crate | Version | Used for | Licence |
|---|---|---|---|
| [serde_json](https://github.com/serde-rs/json) | 1.0.157 | JSON | MIT or Apache-2.0 |
| [egui and eframe](https://github.com/emilk/egui) | 0.36.2 | the windows | MIT or Apache-2.0 |
| [zenoh](https://github.com/eclipse-zenoh/zenoh) | 1.7.1 | a namespace over Zenoh | EPL-2.0 or Apache-2.0 |
| [rumqttc](https://github.com/bytebeamio/rumqtt) | 0.25.1 | a namespace over MQTT | Apache-2.0 |
| [rustls](https://github.com/rustls/rustls) | 0.23.47 | TLS | Apache-2.0, ISC or MIT |

With certificates, Zenoh brings its TLS link (`zenoh-link-tls`, EPL-2.0 or Apache-2.0) and the public authorities of
`webpki-roots` 1.0.12 (CDLA-Permissive-2.0), which this project does not use.

The windows also hold three fonts, in `tools/cam-console/assets/fonts/`: Inter 4.1 and JetBrains Mono 2.304 (SIL Open Font
License 1.1), Lucide 1.74.0 (ISC). Dependencies of these crates: [`tools/README.md`](../tools/README.md#dependencies).

## Where the code comes from

- **ActressMAS**, by Florin Leon: the framework follows its behaviour, and the ports of `Examples/tests/iso/ports/` follow
  its examples line by line. Its repository is under the Apache License 2.0
  ([LICENSE-ActressMAS](../LICENSE-ActressMAS)), while the C# files of its core and most of its examples carry a GNU
  General Public License notice that names no version.
- **Its data files**, copied in `Examples/tests/iso/data/`, carry no notice of their own.
- **Two benchmarks**, `tests/bench/Wsg.cpp` and `tests/bench/Flockers.cpp`, port models of Antelmi et al.,
  "Experimenting with Agent-Based Model Simulation Tools", *Applied Sciences* 13(1), 13, 2023. Their
  [repository](https://github.com/isislab-unisa/ABM_Comparison) is under the Apache License 2.0; some of its C# files,
  adapted from an example of ActressMAS, keep its GNU General Public License notice. They are not copied here: `Examples/tests/tools/csharp-ref/`
  compiles them from that repository.
- **The lock-free queue**, `include/CPPActressMAS/detail/MPSCQueue.hpp`, comes from
  [CppBenchmark](https://github.com/chronoxor/CppBenchmark) by Ivan Shynkarenka, where the file is in the public domain
  (Unlicense).
