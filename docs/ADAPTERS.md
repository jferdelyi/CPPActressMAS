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
| the bus gives an order | `AdapterContext::tell(request, content)` | a station publishes its power |
| the bus asks | `AdapterContext::ask(request, content, timeout)` | an operator asks the state of the site |
| an agent acts on the bus | the agent sends to the adapter | the supervisor lowers the setpoint of a station |

**A bus never reaches an agent.** It makes requests, by their names, and the environment answers those it declared:

``` cpp
l_environment.answer("state", [&](const cam::Message&) { return l_environment.agents_count(); });  // answered here
l_environment.answer_by("power", "supervisor");                                                    // or by an agent
```

Any other request is refused ([06-ask](../Examples/06-ask/README.md)).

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
it. [`usages/adapter.cpp`](../Examples/usages/adapter.cpp) is a whole one, in a few lines.

- **The agents reach it as an agent**: by its id, its name or a fragment of it, from this environment or another. By name,
  an agent of that name comes first.
- **It is not an agent**: no turn, no broadcast, not counted. An environment with adapters only stays alive with
  `m_stop_if_empty = false`.
- **`receive` must not block.** It is called between two turns, in the order of the messages; a slow bus queues its
  writes.
- **The context may be used from any thread.** `AdapterContext::send(id, content)` replies to an agent that wrote to the
  adapter.
- **`cam-admin` is a reserved name**: no adapter takes it.

**Carried by a client.** `cam::Client::attach` makes a gateway, a program with adapters and no agent. A client answers no
request: the route names the environment it asks (`m_environment`). There, the adapter may write by id to the agents that
wrote to it, and to no other.

## Routes

The adapters of this library turn a pattern of their bus into a request with a `cam::AdapterRoute`:

``` cpp
struct AdapterRoute {
	std::string m_pattern;        // an MQTT topic filter, an HTTP path
	std::string m_request;        // the request it makes
	bool m_payload_only = false;  // true: the payload alone, as it came
	std::string m_environment;    // the environment asked; empty: the one that holds the adapter
};
```

By default the request comes with the payload and where it was sent (`{"topic": ..., "payload": ...}` for MQTT,
`{"path": ..., "payload": ...}` for HTTP). With `m_payload_only`, it is the payload alone: a JSON value, or a text.

**The administration channel through a bus.** A route to the request `cam-admin`, with the payload alone, reaches the
administration service of the environment ([`ADMIN.md`](ADMIN.md)). It reads only, unless the adapter is attached with
`Environment::attach(adapter, cam::AdminRole::Act)`: then let in only those who may act.

``` cpp
cam::MqttAdapterConfig{.m_ask = {{"site/admin", "cam-admin", true}}};     // a tool publishes {"cam-admin": 1, "op": "agents"}
cam::RestAdapterConfig{.m_ask = {{"/v1/cam-admin", "cam-admin", true}}};  // curl -d '{"cam-admin":1,"op":"agents"}' .../v1/cam-admin
```

## The MQTT adapter

`cam::MqttAdapter` ([`adapter/mqtt/MqttAdapter.h`](../transports/adapter/mqtt/MqttAdapter.h)), built with the option
`CAM_ADAPTER_MQTT`, on by default with the MQTT transport (it uses its libmosquitto), off without it: the library
`CPPActressMAS_mqtt_adapter`, which a program links.

``` cpp
auto l_stations = std::make_shared<cam::MqttAdapter>("stations", cam::MqttAdapterConfig{
	.m_host = "127.0.0.1", .m_port = 1883,
	.m_push = {{"site/stations/+/power", "power"}},   // an order: the request "power"
	.m_ask = {{"site/operator/state", "state"}}});   // a question: the request "state" (MQTT 5)
l_environment.attach(l_stations);
// in an agent: act on the bus
send_by_name("stations", cam::json{{"topic", "site/stations/07/setpoint"}, {"payload", 32}});
```

| Gesture | Contract |
|---|---|
| push | a message on a topic of a filter of `m_push` (MQTT wildcards `+` and `#`) makes the request of its route with `{"topic": "...", "payload": ...}`, or its payload alone |
| ask | a message on a topic of a filter of `m_ask` makes the request of its route, with the same content; the answer is published on the response topic of the question (MQTT 5), with its correlation data; a question without a response topic is counted and left; a topic of both lists is asked |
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

`statistics()` counts what the adapter did: pushed, asked, answered, unanswered (nobody answers that request, no reply in
`m_ask_timeout`, the environment ended), without response topic, published, refused (a message of an agent that is not
an order, a publication the broker refused, an order nobody takes, a question
beyond the bound). The questions wait for their turn: one at a time awaits its reply, at most
`m_max_questions` (1024, 0 for no bound) wait behind it, and one more is not asked and gets no answer.

The example `11-adapter` plays a site of charging stations behind an MQTT adapter: `AdapterMqtt [host port]` ([Examples/11-adapter/README.md](../Examples/11-adapter/README.md)).

## The REST adapter

`cam::RestAdapter` ([`adapter/rest/RestAdapter.h`](../transports/adapter/rest/RestAdapter.h)), built with the option
`CAM_ADAPTER_REST` (cpp-httplib 0.71.0, one header, fetched by CMake), the library `CPPActressMAS_rest_adapter`, serves
HTTP/1.1, or HTTPS with a certificate. It listens on `127.0.0.1` by
default: the machine only.

``` cpp
auto l_web = std::make_shared<cam::RestAdapter>("web", cam::RestAdapterConfig{
	.m_port = 8080,                                          // 0: a free port, read by port()
	.m_token = l_token,                                      // asked of each request
	.m_push = {{"/v1/stations/:id/power", "power"}},         // an order: the request "power"
	.m_ask = {{"/v1/site/state", "state"},                   // a question: the request "state"
			  {"/v1/cam-admin", "cam-admin", true}}});       // and the administration service
l_environment.attach(l_web);
// in an agent: set the value of a path, read by a GET
send_by_name("web", cam::json{{"path", "/v1/stations/07/setpoint"}, {"payload", 32}});
```

| Gesture | Contract |
|---|---|
| push | a POST on a path of `m_push` makes the request of its route with `{"path": "...", "payload": ...}`, or its payload alone; answered 202 |
| ask | a GET or a POST on a path of `m_ask` makes the request of its route, with the same content; the answer is the body of the answer (200), `application/json` for a JSON value, `text/plain` for a text |
| act | a message of an agent to the adapter, `{"path": "/...", "payload": ...}` (a JSON value or a JSON text), is the value of that path: a GET of the path reads the last one (200), 404 before any |

A path is exact, or takes `:name` segments (`/v1/stations/:id/power`); the content carries the path received. A body is
read as JSON when it is JSON, as a text otherwise; the parameters of a GET are a JSON object of strings (`?unit=kW` gives
`{"unit": "kW"}`).

| Status | When |
|---|---|
| 401 | the token is missing or wrong |
| 403 | without a token, a request from the page of another site, or for another name than the machine |
| 404 | a path without route nor value; an order or a question that its environment does not answer |
| 405 | a method that the path does not take, on a route or a path holding a value: `Allow` gives the ones it takes (`GET, POST` on a question; `POST` on a push, with `GET` once it holds a value; `GET` on a value) |
| 413 | a body larger than `m_max_body` (1 MiB) |
| 502 | a push or a question the network refused (its error in the body) |
| 503 | the environment ended, or the adapter closes while the question waits |
| 504 | no reply within `m_ask_timeout` |

- **Who may ask.** With `m_token`, each request carries it (`Authorization: Bearer <token>`), on any path. Without one,
  the adapter serves the programs of the machine and refuses the pages of other sites, that a browser of the machine
  shows (their `Origin`, `Sec-Fetch-Site` and `Host` tell them). Listening on another address than the machine's then
  fails `attach` (`InvalidConfiguration`). `m_allow_anonymous` lifts both: anyone is served.
- **HTTPS.** `m_certificate_file` and `m_key_file` (PEM) encrypt the connections, TLS 1.2 at least. `m_client_ca_file` also
  asks each client for a certificate that this authority signed: it may then listen beyond the machine without a token.
  It needs OpenSSL, option `CAM_ADAPTER_REST_TLS`, on by default but under Windows, where it was not tried.
- **Threads.** The server has its own thread and `m_threads` workers (4); a question holds one until its reply or its
  deadline. At most `m_max_queued` requests (1024, 0 for no bound) wait for a worker: one more is turned away, its
  connection closed without an answer (cpp-httplib does so), and counted refused. `receive` only keeps the value and
  returns. `detach` ends the questions in progress (503), then stops.
- **One server on a port.** The port is bound exclusively: an address already taken fails `attach`.
- **SIGPIPE.** The server of cpp-httplib ignores SIGPIPE for the whole process (Linux, macOS), as most servers do; the
  paths of CPPActressMAS protect their own sockets and do not depend on it.

`statistics()` counts pushed, asked, answered, unanswered, values set, values read, and refused (a message of an agent
that is not an order, a request nobody takes, one answered 401 or 403, one beyond `m_max_queued`). The example `Adapter`
(`Examples/11-adapter`) plays a site of charging stations, an operator and a tool over HTTP.

## Rights

An adapter checks who asks with the means of its bus: a token or a certificate for REST, the users and the certificates of the broker for
MQTT. All those it lets in have the same rights: the administration service reads through an adapter, unless the adapter
is attached with the role `act` ([`ADMIN.md`](ADMIN.md), Who can read and act). [SECURITY.md](../SECURITY.md) gives the
safe settings. A message from an adapter already carries the id of the
adapter as sender.
