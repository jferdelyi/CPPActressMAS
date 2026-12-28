# The MQTT adapter

Joins an environment to an MQTT bus: sensors, stations, machines that know nothing of agents. Option
`CAM_ADAPTER_MQTT` (on with the MQTT transport), library `CPPActressMAS_mqtt_adapter`.

``` cpp
#include <adapter/mqtt/MqttAdapter.h>

auto l_stations = std::make_shared<cam::MqttAdapter>("stations", cam::MqttAdapterConfig{
	.m_host = "127.0.0.1",
	.m_push = {{"site/stations/+/power", "power"}}});   // each message is the request "power"
l_environment.answer_by("power", "supervisor");         // the agent that takes it
l_environment.attach(l_stations);
```

An agent writes to the bus by sending to `stations` a JSON value with a `topic` and a `payload`.

| File | What it holds |
|---|---|
| `MqttAdapter.h` | the adapter, its settings and its counters |

- **Encrypted with `m_tls`**, off by default: [SECURITY.md](../../../SECURITY.md).
- The whole contract: [docs/ADAPTERS.md](../../../docs/ADAPTERS.md#the-mqtt-adapter). An example:
  [11-adapter](../../../Examples/11-adapter/README.md), program `AdapterMqtt`.
