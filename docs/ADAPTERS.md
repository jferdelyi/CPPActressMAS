# Adapters

An adapter joins an environment to a bus that knows nothing of agents: HTTP, MQTT, Modbus, another system. Two are ready,
[REST](#the-rest-adapter) and [MQTT](#the-mqtt-adapter), and [yours](#write-yours) takes four functions.

| Who | Does | Example |
|---|---|---|
| the bus | asks, and waits for the answer | an operator reads the state of a site |
| the bus | gives an order | a station publishes its power |
| an agent | writes to the adapter, which acts on the bus | the supervisor lowers the setpoint of a station |

**The bus asks the environment.** It makes requests, by their names, and the environment answers those it declared:

``` cpp
l_environment.answer("state", [&](const cam::Message&) { return l_environment.agents_count(); });  // answered here
l_environment.answer_by("power", "supervisor");                                                    // or by an agent
```

A request may also name an agent the environment opened with `make_public`. Any other is refused
([06-ask](../Examples/06-ask/README.md)). The example
[11-adapter](../Examples/11-adapter/README.md) plays a site of charging stations, over HTTP and over MQTT.

Between your own programs, you need no adapter: [link the environments](NETWORK.md).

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

**The administration through a bus**: a route to the request `cam-admin`, with the payload alone. It only reads, unless the
adapter is attached with `Environment::attach(adapter, cam::AdminRole::Act)`; all those the bus lets in may then act.

``` cpp
cam::MqttAdapterConfig{.m_ask = {{"site/admin", "cam-admin", true}}};     // a tool publishes {"cam-admin": 1, "op": "agents"}
cam::RestAdapterConfig{.m_ask = {{"/v1/cam-admin", "cam-admin", true}}};  // curl -d '{"cam-admin":1,"op":"agents"}' .../v1/cam-admin
```

## The MQTT adapter

[`MqttAdapter.h`](../transports/adapter/mqtt/MqttAdapter.h), library `CPPActressMAS_mqtt_adapter`, option
`CAM_ADAPTER_MQTT`: on with the MQTT transport.

``` cpp
auto l_stations = std::make_shared<cam::MqttAdapter>("stations", cam::MqttAdapterConfig{
	.m_host = "127.0.0.1", .m_port = 1883,
	.m_push = {{"site/stations/+/power", "power"}},   // an order: the request "power"
	.m_ask = {{"site/operator/state", "state"}}});   // a question: the request "state" (MQTT 5)
l_environment.attach(l_stations);
// in an agent: act on the bus
send_by_name("stations", cam::json{{"topic", "site/stations/07/setpoint"}, {"payload", 32}});
```

| | What happens |
|---|---|
| `m_push` | a message on one of these topics (`+` and `#` are the wildcards of MQTT) makes the request of its route |
| `m_ask` | the same, and the answer is published on the response topic of the question, with its correlation data (MQTT 5) |
| an agent sends `{"topic": "...", "payload": ..., "retain": false}` | the payload is published, with quality of service 1 |

- **A payload is JSON when it can be read as JSON** (`42`, `{"q": "state"}`), a text otherwise (`hello`). Published, a string leaves as
  it is, any other value as JSON.
- **A topic of both lists is asked.** A question without a response topic is counted, and left.
- **The questions wait for their turn**, `m_max_questions` at most (1024; 0 for no bound): one more gets no answer.

**Encrypted** with `m_tls`:

| Setting | Role |
|---|---|
| `m_port` | 0 by default: 1883, or 8883 over TLS |
| `m_ca_file` | the authority that signed the broker (PEM); empty: the authorities of the system |
| `m_certificate_file`, `m_key_file` | the certificate of the client and its key, for a broker that asks for one; they need `m_ca_file` |
| `m_verify_peer` | false trusts any broker: for a trial only |

A certificate given without `m_tls` is refused, and `attach` says why a certificate of the broker is not accepted.

`statistics()` counts what was pushed, asked, answered, left unanswered (no such request, no reply within `m_ask_timeout`),
published, and refused: an order badly written, a publication the broker refused, a question beyond the bound.

## The REST adapter

[`RestAdapter.h`](../transports/adapter/rest/RestAdapter.h), library `CPPActressMAS_rest_adapter`, option
`CAM_ADAPTER_REST`. It listens to this machine only, on `127.0.0.1`, until `m_host` says otherwise.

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

| | What happens |
|---|---|
| `m_push` | a POST on one of these paths makes the request of its route; answered 202, without waiting |
| `m_ask` | a GET or a POST makes the request of its route; the answer is the body (200), JSON or text |
| an agent sends `{"path": "/...", "payload": ...}` | a GET of that path now reads this value (200); 404 before |

- **A path** is exact, or has parts with a name (`/v1/stations/:id/power`); the request says which one was called.
- **A body is JSON when it can be read as JSON**, a text otherwise. The parameters of a GET are an object of texts: `?unit=kW` gives
  `{"unit": "kW"}`.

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

**Who may ask**

| Setting | Who is served |
|---|---|
| none | the programs of this machine, not the pages of other sites open in its browser |
| `m_token` | who sends `Authorization: Bearer <token>` |
| `m_client_ca_file` | who has a certificate this authority signed |
| `m_allow_anonymous` | anyone |

Without one of the last three, listening beyond the machine is refused.

**HTTPS** takes `m_certificate_file` and `m_key_file` ([how to make them](CERTIFICATES.md)), TLS 1.2 at least. It needs OpenSSL
and the option `CAM_ADAPTER_REST_TLS`: on by default, off under Windows, where it was not tried.

**Good to know**

- `m_threads` requests are served at once (4), a question holding one until its answer; `m_max_queued` more wait (1024, 0 for
  no bound), and the connection of the next one is closed.
- `detach` ends the questions in progress (503).
- `statistics()` counts what was pushed, asked, answered, left unanswered, set, read and refused.
- Under Linux and macOS, cpp-httplib makes the whole process ignore SIGPIPE, as most servers do.

## Write yours

Derive from [`cam::Adapter`](../include/CPPActressMAS/Adapter.h). [`usages/adapter.cpp`](../Examples/usages/adapter.cpp) is a whole
one, in a few lines.

``` cpp
class Adapter {
public:
	virtual const std::string& name() const = 0;                // unique among the adapters of its environment
	virtual Result<void> open(AdapterContext& p_context) = 0;   // connect to the bus, keep the context
	virtual void close() = 0;                                   // the context is not used any more
	virtual void receive(const MessagePointer& p_message) = 0;  // what an agent sent to it
};
```

| With the context, from any thread | |
|---|---|
| `ask(request, content, timeout)` | makes a request, gives the future of its answer |
| `tell(request, content)` | gives an order |
| `send(id, content)` | answers an agent that wrote to the adapter |

- **The agents write to it as to an agent**: by its id or its name, from this environment or another. An agent of the same name comes
  first.
- **It is not an agent**: no turn, no broadcast, not counted. An environment that has adapters only needs
  `m_stop_if_empty = false`.
- **`receive` must not wait**: the simulation does meanwhile. For a slow bus, keep the message and return.
- **`cam-admin` is a reserved name.**

**Without an environment**, a [`cam::Client`](CONCEPTS.md#clients) carries adapters too: a gateway, on another machine than the
agents. Each route then names the environment it asks (`m_environment`).

An adapter checks who asks with the means of its bus, and gives the same rights to all those it lets in:
[SECURITY.md](../SECURITY.md).
