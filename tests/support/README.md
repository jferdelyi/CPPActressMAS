# What the tests share

The headers here are the target `CPPActressMAS::test_support`.

| File | What it holds |
|---|---|
| `CamTests.cmake` | the CMake functions that declare a test |
| `Recorder.hpp` | where agents write what happens; the test reads it after `start()` |
| `wait_until.hpp` | waits for a condition, with a deadline |
| `Peer.hpp`, `PeerProcess.hpp` | a second process: its agents, and how to start and kill it |
| `MemoryAdapter.hpp` | an adapter whose bus is the test itself |
| `NetworkLike.hpp` | the loopback of the process, told as a network |
| `ListeningRelay.hpp` | stands between two programs and keeps what passes |
| `ActressMasRelay.hpp`, `actressmas_relay.cpp` | a server with the rules of the C# one, without .NET |
| `tcp_probe.hpp`, `environment.hpp` | is a port open; environment variables |
| `doctest_main.cpp` | the `main` of the doctest programs |
| `run_checked.cmake` | makes a wrong exit code fail a test that passes on a regular expression |
| `tsan_suppressions.txt` | the races inside Zenoh and libmosquitto, which are not ours |

## The structure tests

They check the repository, not the behaviour. Each is a script here, unless said otherwise; its top says how it works.

| Test | What it refuses |
|---|---|
| `structure.boundaries` | a file of `transports/` or `Examples/` that reaches the core by a path instead of its targets |
| `structure.headers` | a public header that does not compile alone, or that includes an internal one |
| `structure.install` | an installed core that a program cannot use, or that shows an internal header |
| `structure.openssl` | an MQTT transport that does not build against each OpenSSL given |
| `structure.release_flags` | a Release made for this machine only, unless asked |
| `structure.mimalloc` | mimalloc in a build that did not ask for it, or accepted where it does not work |
| `structure.docs` | a public function without a comment, a usage or a test, a function or a setting missing from `API.md`; a warning of Doxygen |
| `structure.snippets` | a C++ example of a page that does not compile |
| `structure.readme` | a broken link, a main folder without a README, a line too long, a test that does not exist |
| `structure.text_files` | CRLF line endings, a file executable for no reason |
| `structure.test_types` | a type of test that a script or a preset does not know |
| `structure.ports` | two programs that use the same port |
| `structure.metrics` | a file too long, a new cycle, more repeated code than in `../metrics.txt` |
| `structure.mutations` | a mutation that no longer applies (`../tools/mutate.py`) |
| `structure.ci_pins` | an action or an image of the CI that is not pinned by its hash |
| `structure.linux_image` | a Linux image without what the windows of the examples need |

The tests named `..._check` test these scripts, on small folders made for each case.
