# The loopback transport

Links the environments of one machine, without any setting. Internal: a program reaches it by the scheme `loopback`.

| File | What it holds |
|---|---|
| `LoopbackTransport.h` | between the environments of a process, in memory; it can also lose or repeat messages, for the tests |
| `MachineBus.h` | between the processes of a machine, through local sockets |

- **The processes meet in a folder**, one per user and namespace; `CAM_LOCAL_DIR` replaces it.
- **After each message, the reader keeps reading for 200 µs** (`TransportConfig::m_active_read`) before it sleeps: waking a
  thread costs about 40 µs under macOS.
- **A socket that refuses connections for two seconds** was left by a dead process: it is removed.

The format of what travels: [docs/PROTOCOL.md](../../../../docs/PROTOCOL.md#the-machine-bus).
