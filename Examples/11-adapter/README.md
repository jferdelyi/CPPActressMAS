# 11 · adapter: one agent, two buses

An adapter joins a multi-agent system to a bus of the world outside ([docs/ADAPTERS.md](../../docs/ADAPTERS.md)). It
turns a path or a topic into a request that the environment answers, and has the name of an agent: the agents act on the
bus by sending to it. The bus does not know the agents, nor the agents the bus.

A site of charging stations is watched by a supervisor (`Supervisor.hpp`). The stations push their power; the
supervisor lowers the setpoint of a station that draws more than 40 kW, and answers the state of the site to an operator.
The environment declares two requests, `power` and `state`, both answered by the supervisor. The same one runs behind two
adapters:

- `main.cpp` (`Adapter`): a REST adapter on a free port of 127.0.0.1. The setpoint is the value of a path, read by a
  GET, and a tool reads the agents through the administration channel. The HTTP clients are played by cpp-httplib, in
  the program.
- `mqtt.cpp` (`AdapterMqtt`): an MQTT adapter on a broker. The setpoint is published on the bus, and the operator asks
  through MQTT 5 request and response. The stations and the operator are played by libmosquitto, in the program.

## Run it

``` bash
cmake --preset debug
cmake --build --preset debug --target Adapter AdapterMqtt
build/debug/Examples/Adapter
build/debug/Examples/AdapterMqtt 127.0.0.1 1883
```

`AdapterMqtt` needs a broker: `AdapterMqtt [host port]`, or `CAM_MQTT_HOST` and `CAM_MQTT_PORT`, else
`127.0.0.1 1883`. Without one, it says so and exits with 77. `Adapter` is built with `CAM_ADAPTER_REST`, `AdapterMqtt`
with `CAM_ADAPTER_MQTT`.

## What you see

`Adapter`:

```
station 07 setpoint: 32
operator answer: {"state":"supervised","stations":2}
agents: supervisor
2 pushed, 2 answered, 1 set
```

`AdapterMqtt`, with a broker: the same setpoint and the same answer of the operator, then the counters of its
adapter (pushed, answered, published).

## What it uses

| Function | Header | Role here |
|---|---|---|
| `Adapter` | `CPPActressMAS/Adapter.h` | The bridge to the bus, with the name of an agent |
| `Environment::attach(adapter)` | `CPPActressMAS/Environment.h` | Joins the adapter to the site |
| `Environment::answer_by(request, agent)` | `CPPActressMAS/Environment.h` | What the buses may ask, and the agent that answers |
| `RestAdapter`, `RestAdapterConfig` | `adapter/rest/RestAdapter.h` | The paths that give an order (`m_push`) or ask (`m_ask`) |
| `MqttAdapter`, `MqttAdapterConfig` | `adapter/mqtt/MqttAdapter.h` | The topics that give an order or ask |
| `send_by_name(adapter, content)` | `CPPActressMAS/Agent.h` | The supervisor acts on the bus: a value for a path, a message on a topic |

Their tests, `examples.Adapter` and `examples.AdapterMqtt`, check the setpoint, the answer of the operator and, over
HTTP, the list of the agents. `examples.AdapterMqtt` is skipped without a broker.
