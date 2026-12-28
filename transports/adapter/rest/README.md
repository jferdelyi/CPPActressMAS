# The REST adapter

Gives an environment an HTTP address: a web page, a script or `curl` asks it. Option `CAM_ADAPTER_REST`, library
`CPPActressMAS_rest_adapter`.

``` cpp
#include <adapter/rest/RestAdapter.h>

auto l_web = std::make_shared<cam::RestAdapter>("web", cam::RestAdapterConfig{
	.m_port = 8080,
	.m_ask = {{"/v1/site/state", "state"}}});          // this path is the request "state"
l_environment.answer_by("state", "supervisor");   // the agent that answers it
l_environment.attach(l_web);
```

``` bash
curl http://127.0.0.1:8080/v1/site/state
```

| File | What it holds |
|---|---|
| `RestAdapter.h` | the adapter, its settings and its counters |

- **Who may ask**: with `m_token`, whoever has the token; without it, the programs of this machine only.
- **HTTPS** with `m_certificate_file` and `m_key_file`; `m_client_ca_file` also asks each client for a certificate. It needs
  OpenSSL, option `CAM_ADAPTER_REST_TLS` ([SECURITY.md](../../../SECURITY.md)).
- CMake fetches cpp-httplib, one header.
- The whole contract, with each HTTP status: [docs/ADAPTERS.md](../../../docs/ADAPTERS.md#the-rest-adapter). An example:
  [11-adapter](../../../Examples/11-adapter/README.md), program `Adapter`.
