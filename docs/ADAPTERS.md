# Adapters

An adapter connects an environment to an external bus (MQTT, REST, Modbus, OPC UA, another multi-agent system...)
without changing anything else in the system. It is attached to an environment, with or without agents, or to a
`cam::Client`, a gateway without agents of its own.

## The model

An environment has one local path, always (the loopback, in the process and on the machine), and at most one network
path (Zenoh, MQTT or ActressMAS): these carry the protocol of CPPActressMAS between environments. An external bus is not
a path: it speaks its own protocol, and an adapter translates. An environment has from zero to any number of adapters.

Three gestures cross an adapter:

| Gesture | Through | Example |
|---|---|---|
| the bus pushes | `AdapterContext::send`, `send_by_name` | a station publishes its power, the supervisor receives it |
| the bus asks | `AdapterContext::ask`, `ask_by_name` | an operator asks the state of the site, the supervisor answers |
| an agent acts on the bus | the agent sends to the adapter | the supervisor lowers the setpoint of a station |

## The interface

An adapter derives from `cam::Adapter` ([`Adapter.h`](../CPPActressMAS/Adapter.h)):

``` cpp
class Adapter {
public:
	virtual const std::string& name() const = 0;                          // unique among the adapters of its environment
	virtual transport::Result<void> open(AdapterContext& p_context) = 0;  // connect to the bus, keep the context
	virtual void close() = 0;                                             // the context is not used any more
	virtual void receive(const MessagePointer& p_message) = 0;            // what an agent sent to it
};
```

`Environment::attach(adapter)` gives it the id and the name of an agent and opens it; `Environment::detach(name)` closes
it. `cam::Client::attach` and `detach` do the same for a gateway.

- **Reached as an agent.** A message sent to the adapter by id, by name or by fragment of name reaches it, from this
  environment or from another one: the adapter is announced like an agent (presence, directory events). By name with
  `first_only`, the agents of that name come first.
- **Not an agent.** It has no turns and no behavior, receives no broadcast, and does not count as an agent: an
  environment with adapters only stays idle (`EnvironmentConfig::m_stop_if_empty = false`) and still serves them.
- **Received at the turn boundary.** `receive` is called at the turn boundary (or when an idle environment wakes), on
  the thread of the environment, in the order the messages were sent. It must not block: a bus that writes slowly queues
  the write. It is never called while the adapter closes.
- **Sending and asking.** The context sends and asks as the outside of the agents does, under the id and the name of
  the adapter: the reply of an agent to what the adapter sent comes back to it. `send_by_name` and `ask_by_name` reach
  the first agent of the name in each environment, here and, once the environment is connected, in the others. The
  context can be used from any thread (the threads of the bus).

## Rights

Version 1 has no rights. When they come, an adapter authenticates at the edge with the means of its bus (a token over
HTTPS, the users and ACLs of an MQTT broker, the users of OPC UA) and may filter its routes; the environment authorises,
because a client of the protocol passes through no adapter. A message from an adapter already carries the id of the
adapter as sender.
