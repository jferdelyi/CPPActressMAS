# CPPActressMAS: loopback transport

The transport of the environments of one machine, always compiled in, with no dependency. Internal: neither installed
nor included outside the core and its tests; an environment reaches it by the scheme `loopback`, without configuration.

| File | Role |
|---|---|
| `LoopbackTransport.{h,cpp}` | In-memory transport between the environments of one process, optionally serializing, with fault injection for the tests; with its machine scope (`LoopbackOptions::m_machine`, set by the facade), the other processes of the machine in the namespace too, through `MachineBus`. `Facade` shares one instance per namespace (`loopback://<namespace>`); one built by hand stays in its process. |
| `MachineBus.{h,cpp}` | The processes of one machine linked by local sockets: a rendezvous folder per user and namespace (`CAM_LOCAL_DIR` replaces it), one socket per process, direct links between all; one reader thread that keeps reading for `TransportConfig::m_active_read` (200 µs) after each message instead of sleeping, since waking a sleeping thread costs about 40 µs under macOS; closing wakes the reader at once (a connection to its own socket) instead of waiting for its sleep (50 ms at most); the end of a link takes the environments of its process offline. A socket that refuses connections for two seconds is left by a dead process and removed. |
