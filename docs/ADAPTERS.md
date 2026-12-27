# Adapters

An adapter connects an environment to an external bus (MQTT, REST, Modbus, OPC UA, another multi-agent system...)
without changing anything else in the system. It is attached to an environment, with or without agents, or to a
`cam::Client`, a gateway without agents of its own.

## The model

An environment has one local path, always (the loopback, in the process, and on the machine when it asks for it with
`Protocol::Loopback`), and at most one network path (Zenoh, MQTT or ActressMAS): these carry the protocol of
CPPActressMAS between environments. An external bus is not a path: it speaks its own protocol, and an adapter
translates. An environment has from zero to any number of adapters.

Three gestures cross an adapter:

| Gesture | Through | Example |
|---|---|---|
| the bus pushes | `AdapterContext::send`, `send_by_name` | a station publishes its power, the supervisor receives it |
| the bus asks | `AdapterContext::ask`, `ask_by_name` | an operator asks the state of the site, the supervisor answers |
| an agent acts on the bus | the agent sends to the adapter | the supervisor lowers the setpoint of a station |

## The interface

An adapter derives from `cam::Adapter` ([`Adapter.h`](../include/CPPActressMAS/Adapter.h)):

``` cpp
class Adapter {
public:
	virtual const std::string& name() const = 0;                          // unique among the adapters of its environment
	virtual Result<void> open(AdapterContext& p_context) = 0;  // connect to the bus, keep the context
	virtual void close() = 0;                                             // the context is not used any more
	virtual void receive(const MessagePointer& p_message) = 0;            // what an agent sent to it
};
```

`Environment::attach(adapter)` gives it the id and the name of an agent and opens it; `Environment::detach(name)` closes
it. `cam::Client::attach` and `detach` do the same for a gateway: the presence of the client lists its adapters, so that
the agents of the namespace reach and answer them, though no list of environments shows the client itself
([`PROTOCOL.md`](PROTOCOL.md), A client). A client has no agent nor administration service: an adapter it carries asks
the agents and the environments of the namespace, not those of its client.

- **Reached as an agent.** A message sent to the adapter by id, by name or by fragment of name reaches it, from this
  environment or from another one: the adapter is announced like an agent (presence, directory events). By name, the
  agents of that name come first; the adapter has its turn without one, or with `m_to_all`.
- **Not an agent.** It has no turns and no behavior, receives no broadcast, and does not count as an agent: an
  environment with adapters only stays idle (`EnvironmentConfig::m_stop_if_empty = false`) and still serves them.
- **Received at the turn boundary.** `receive` is called at the turn boundary (or when an idle environment wakes), on
  the thread of the environment, in the order the messages were sent. It must not block: a bus that writes slowly queues
  the write. It is never called while the adapter closes.
- **Sending and asking.** The context sends and asks as the outside of the agents does, under the id and the name of
  the adapter: the reply of an agent to what the adapter sent comes back to it. `send_by_name` and `ask_by_name` reach
  the first agent of the name in each environment, here and, once the environment is connected, in the others.
  Offline, the environment knows every agent: `send_by_name` to a name no agent nor adapter has fails with
  `UnknownDestination`, so that the adapter counts it (an agent's own send drops such a message, as in ActressMAS);
  online, another environment may have the name, and the message goes there. The context can be used from any thread
  (the threads of the bus).
- **Bounds at the edge.** The boxes of the environment (of its agents, its adapters, its administration service)
  have no bound, as in ActressMAS: the agents fill them, and the requests of a bus reach them through the queues of
  its adapter, which are bounded (`m_max_queued` of the REST adapter, `m_max_questions` of the MQTT one).
- **A reserved name.** `cam-admin` is the name of the administration service of the environment: `attach` refuses an
  adapter of that name (`AlreadyExists`), as `add` refuses an agent of that name.

## Routes

The adapters of this library map a pattern of their bus to the name of an agent with a `cam::AdapterRoute`:

``` cpp
struct AdapterRoute {
	std::string m_pattern;        // an MQTT topic filter, an HTTP path
	std::string m_agent;          // the name of the agent
	bool m_payload_only = false;  // true: the payload alone, as it came
};
```

By default the agent receives the payload wrapped with where it came from (`{"topic": ..., "payload": ...}` for MQTT,
`{"path": ..., "payload": ...}` for HTTP). With `m_payload_only`, it receives the payload alone: a JSON value, or a text.

**The administration service through any adapter.** A route to the name `cam-admin` with the payload alone reaches the
administration service of the environment ([`ADMIN.md`](ADMIN.md)), which reads the request as its own protocol: the
adapter knows nothing of administration. Through an adapter, the service reads only: an adapter attached with
`Environment::attach(adapter, cam::AdminRole::Act)` may also act (pause, a turn, add, remove, move), so that its bus must
let in only those who may.

``` cpp
.m_ask = {{"site/admin", "cam-admin", true}}      // MQTT: a tool publishes {"cam-admin": 1, "op": "agents"}
.m_ask = {{"/v1/cam-admin", "cam-admin", true}}   // HTTP: curl -d '{"cam-admin":1,"op":"agents"}' .../v1/cam-admin
```

## The MQTT adapter

`cam::MqttAdapter` ([`adapter/mqtt/MqttAdapter.h`](../transports/adapter/mqtt/MqttAdapter.h)), built with the option
`CAM_ADAPTER_MQTT`, on by default with the MQTT transport (it uses its libmosquitto), off without it: the library
`CPPActressMAS_mqtt_adapter`, which a program links.

``` cpp
auto l_stations = std::make_shared<cam::MqttAdapter>("stations", cam::MqttAdapterConfig{
	.m_host = "127.0.0.1", .m_port = 1883,
	.m_push = {{"site/stations/+/power", "supervisor"}},   // the bus pushes to the agent "supervisor"
	.m_ask = {{"site/operator/state", "supervisor"}}});   // the bus asks it (MQTT 5)
l_environment.attach(l_stations);
// in an agent: act on the bus
send_by_name("stations", cam::json{{"topic", "site/stations/07/setpoint"}, {"payload", 32}});
```

| Gesture | Contract |
|---|---|
| push | a message on a topic of a filter of `m_push` (MQTT wildcards `+` and `#`) is sent to the agent of the name as `{"topic": "...", "payload": ...}`, or its payload alone |
| ask | a message on a topic of a filter of `m_ask` is asked to the agent of the name, with the same content; its reply is published on the response topic of the question (MQTT 5), with its correlation data; a question without a response topic is counted and left; a topic of both lists is asked |
| act | a message of an agent to the adapter, `{"topic": "...", "payload": ..., "retain": false}` (a JSON value or a JSON text), is published |

**TLS.** `m_tls` encrypts the connection and checks the certificate of the broker, as `Protocol::Mqtts` does for the
transport:

| Setting | Role |
|---|---|
| `m_port` | 0 by default: 1883, or 8883 over TLS |
| `m_ca_file` | the authority that signed the broker (PEM); empty: the authorities of the system |
| `m_certificate_file`, `m_key_file` | the certificate of the client and its key, for a broker that asks for one; they need `m_ca_file` |
| `m_verify_peer` | false trusts any broker: for a trial only |

A certificate given without `m_tls` is refused, and `attach` says why a certificate of the broker is not accepted.

A payload of the bus is read as JSON when it is JSON (`42`, `{"q": "state"}`), as a text otherwise (`hello`). A
payload published is the string itself for a string, compact JSON for any other value. The quality of service is 1.

`statistics()` counts what the adapter did: pushed, asked, answered, unanswered (no agent of the name, no reply in
`m_ask_timeout`, the environment ended), without response topic, published, refused (a message of an agent that is not
an order, a publication the broker refused, a message of the bus no agent could take, offline a name nobody has, a
question beyond the bound). The questions wait for their turn: one at a time awaits its reply, at most
`m_max_questions` (1024, 0 for no bound) wait behind it, and one more is not asked and gets no answer.

The example `11-adapter` plays a site of charging stations behind an MQTT adapter: `AdapterMqtt [host port]` ([Examples/11-adapter/README.md](../Examples/11-adapter/README.md)).

## The REST adapter

`cam::RestAdapter` ([`adapter/rest/RestAdapter.h`](../transports/adapter/rest/RestAdapter.h)), built with the option
`CAM_ADAPTER_REST` (cpp-httplib 0.71.0, one header, fetched by CMake), the library `CPPActressMAS_rest_adapter`, serves
HTTP/1.1. It listens on `127.0.0.1` by
default: the machine only.

``` cpp
auto l_web = std::make_shared<cam::RestAdapter>("web", cam::RestAdapterConfig{
	.m_port = 8080,                                          // 0: a free port, read by port()
	.m_token = l_token,                                      // asked of each request
	.m_push = {{"/v1/stations/:id/power", "supervisor"}},    // the bus pushes to the agent "supervisor"
	.m_ask = {{"/v1/site/state", "supervisor"},              // the bus asks it
			  {"/v1/cam-admin", "cam-admin", true}}});       // and the administration service
l_environment.attach(l_web);
// in an agent: set the value of a path, read by a GET
send_by_name("web", cam::json{{"path", "/v1/stations/07/setpoint"}, {"payload", 32}});
```

| Gesture | Contract |
|---|---|
| push | a POST on a path of `m_push` is sent to the agent of the name as `{"path": "...", "payload": ...}`, or its payload alone; answered 202 |
| ask | a GET or a POST on a path of `m_ask` is asked to the agent of the name, with the same content; its reply is the body of the answer (200), `application/json` for a JSON value, `text/plain` for a text |
| act | a message of an agent to the adapter, `{"path": "/...", "payload": ...}` (a JSON value or a JSON text), is the value of that path: a GET of the path reads the last one (200), 404 before any |

A path is exact, or takes `:name` segments (`/v1/stations/:id/power`); the content carries the path received. A body is
read as JSON when it is JSON, as a text otherwise; the parameters of a GET are a JSON object of strings (`?unit=kW` gives
`{"unit": "kW"}`).

| Status | When |
|---|---|
| 401 | the token is missing or wrong |
| 403 | without a token, a request from the page of another site, or for another name than the machine |
| 404 | a path without route nor value; a push or a question to a name no agent has, when the environment knows every agent (offline) |
| 405 | a method that the path does not take, on a route or a path holding a value: `Allow` gives the ones it takes (`GET, POST` on a question; `POST` on a push, with `GET` once it holds a value; `GET` on a value) |
| 413 | a body larger than `m_max_body` (1 MiB) |
| 502 | a push or a question the network refused (its error in the body) |
| 503 | the environment ended, or the adapter closes while the question waits |
| 504 | no reply within `m_ask_timeout` (an online environment cannot tell at once that a name is unknown: it waits too) |

- **Who may ask.** With `m_token`, each request carries it (`Authorization: Bearer <token>`), on any path. Without one,
  the adapter serves the programs of the machine and refuses the pages of other sites, that a browser of the machine
  shows (their `Origin`, `Sec-Fetch-Site` and `Host` tell them). Listening on another address than the machine's then
  fails `attach` (`InvalidConfiguration`). `m_allow_anonymous` lifts both: anyone is served.
- **Threads.** The server has its own thread and `m_threads` workers (4); a question holds one until its reply or its
  deadline. At most `m_max_queued` requests (1024, 0 for no bound) wait for a worker: one more is turned away, its
  connection closed without an answer (cpp-httplib does so), and counted refused. `receive` only keeps the value and
  returns. `detach` ends the questions in progress (503), then stops.
- **One server on a port.** The port is bound exclusively: an address already taken fails `attach`.
- **SIGPIPE.** The server of cpp-httplib ignores SIGPIPE for the whole process (Linux, macOS), as most servers do; the
  paths of CPPActressMAS protect their own sockets and do not depend on it.

`statistics()` counts pushed, asked, answered, unanswered, values set, values read, and refused (a message of an agent
that is not an order, a request no agent could take, one answered 401 or 403, one beyond `m_max_queued`). The example `Adapter`
(`Examples/11-adapter`) plays a site of charging stations, an operator and a tool over HTTP.

## Rights

An adapter checks who asks with the means of its bus: a token for REST, the users and the certificates of the broker for
MQTT. All those it lets in have the same rights: the administration service reads through an adapter, unless the adapter
is attached with the role `act` ([`ADMIN.md`](ADMIN.md), Who can read and act). [SECURITY.md](../SECURITY.md) gives the
safe settings. A message from an adapter already carries the id of the
adapter as sender.
