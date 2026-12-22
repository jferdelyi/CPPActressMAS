# 09 · network: two processes talk

Two programs run apart and their agents talk. One process runs the `pong` agent, the other the `ping` agent: the ping
agent asks the pong agent for news, by its name, and the pong agent answers twice, to the id of its sender. When the
ping agent has both answers, it says thanks, and both processes stop.

Without a protocol, the processes of one machine meet on its machine bus (`docs/PROTOCOL.md`): sockets of the machine,
no network, nothing to start. A protocol after the role takes them through a network instead, Zenoh or MQTT, with the
host and the port of its meeting point when they are not the defaults. A network opens only when it is asked for.

A message by name reaches the environments known when it leaves: the ping agent waits until its environment sees the
one named `pong`, then asks. Started the other way round, ping before pong, the example works the same.

## Run it

``` bash
cmake --preset debug
cmake --build --preset debug --target Network
build/debug/Examples/Network pong
```

Then, in another terminal:

``` bash
build/debug/Examples/Network ping
```

Through Zenoh, the pong process first (it listens on the meeting point, 127.0.0.1 by default):

``` bash
build/debug/Examples/Network pong zenoh
build/debug/Examples/Network ping zenoh
```

Through MQTT, with a broker on 127.0.0.1:1883: `Network pong mqtt`, then `Network ping mqtt`.

## What you see

In the terminal of pong:

```
pong: any news? from ping
pong: thanks from ping
```

In the terminal of ping:

```
ping: the sea is calm
ping: the wind rises
```

## What it uses

| Function | Header | Role here |
|---|---|---|
| `NetworkConfig` | `CPPActressMAS/NetworkConfig.h` | The namespace where the processes meet, and the protocol when there is one |
| `protocol_of(name)` | `CPPActressMAS/NetworkConfig.h` | The protocol named on the command line |
| `Environment::connect()` | `CPPActressMAS/Environment.h` | Joins the network of the configuration; without protocol, the machine bus is joined at `start()` |
| `Environment::environments()` | `CPPActressMAS/Environment.h` | The environments seen, by their name, here `pong` |
| `transport::SendOptions::m_scope` | `CPPActressMAS/transport/Types.h` | `Scope::Network`: the message by name leaves the process |
| `Message::get_sender()` | `CPPActressMAS/Message.h` | The answer goes back to an id, in the other process |

Its test, `examples.Network` ([`tests/examples/network.cpp`](../tests/examples/network.cpp)), starts both processes
on a machine bus of its own and checks what each one prints.
