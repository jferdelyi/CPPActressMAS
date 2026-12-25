# What the network transports share

Used by [MQTT](../../../../transports/transport/mqtt/README.md) and [Zenoh](../../../../transports/transport/zenoh/README.md).

| File | What it holds |
|---|---|
| `PresenceCache.h` | the last presence of each environment, told again to who arrives late |
| `Worker.h` | one thread that runs jobs in order: a callback of Zenoh cannot call Zenoh itself |
