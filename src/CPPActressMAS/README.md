# CPPActressMAS: sources of the core

The sources of the core, at the paths of their headers in
[`include/CPPActressMAS/`](../../include/CPPActressMAS/README.md), which documents each file: `Environment.cpp` here
implements `include/CPPActressMAS/Environment.h`. Here too, the internal headers: only the core includes them, and the
tests that reach them through the target `cam_core_internal`; they are neither installed nor seen by a program, a
transport or an example.

| File | Role |
|---|---|
| `detail/Admin.h` | The answers of the administration channel ([`detail/`](../../include/CPPActressMAS/detail/README.md)). |
| `detail/TestHooks.h` | Points where a test acts in the middle of the work of the core, empty outside the tests: `set_before_serve`, called before an adapter receives its messages. |
| [`transport/loopback/`](transport/loopback/README.md): `LoopbackTransport.h`, `MachineBus.h` | The transport of the environments of one machine, reached by the scheme `loopback`. |
| `transport/codec/CompactCodec.h`, `transport/codec/JsonCodec.h` | Envelope codecs 1 and 3, chosen by `make_codec` ([`codec/`](../../include/CPPActressMAS/transport/codec/README.md)). |

## Notes
- **Includes**: every header of the core is included as `<CPPActressMAS/...>`, a public one or an internal one. The core
  compiles with two include folders, `include/` and `src/`; whoever links it gets `include/` alone.
- **Checks**: `structure.headers` compiles each public header with `include/` alone, so a public header that includes an
  internal one fails, and `structure.install` checks that the installed headers are those of `include/CPPActressMAS`
  ([`tests/support/`](../../tests/support/README.md)).
