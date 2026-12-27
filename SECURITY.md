# Security

CPPActressMAS is made for **a machine and a network you trust**. It is under development: no version is supported yet,
fixes go to `main`.

## Report a vulnerability

Use **Report a vulnerability** in the Security tab of the repository on GitHub. The report stays private. Please do not
open a public issue for it.

## Who is trusted

| Where a request comes from | What it may do by default | Change it with |
|---|---|---|
| Your own user, on the same machine | everything: messages, administration, moves | `EnvironmentConfig::m_admin_rights.m_machine` |
| Another user of the machine | nothing, but through a REST adapter without a token: any user may call 127.0.0.1 | `RestAdapterConfig::m_token` |
| A web page open in a browser of the machine | nothing: a REST adapter answers 403 to the pages of other sites | `m_token`, or `m_allow_anonymous` |
| Anyone who joins the namespace over the network | messages, agents that move in, reading the administration channel | `m_admin_rights.m_network`, `m_accepted_agent_types` |
| An external bus, through an adapter | what its routes allow; the administration channel is read only | the role given to `Environment::attach()` |

A namespace keeps systems apart. **It is not a password.**

## What is encrypted, and who is checked

| Path | Encrypted | Identity checked |
|---|---|---|
| Between the processes of a machine | no: local sockets | by the system: one user only |
| MQTT transport | yes with `Protocol::Mqtts` | the broker, by its certificate; the client, by a password or a certificate |
| Zenoh transport | **no** | **no** |
| ActressMAS transport | **no** | **no** |
| MQTT adapter | yes with `m_tls` | the broker, by its certificate; the client, by a password or a certificate |
| REST adapter | **no**: HTTP only | the client, by a token (`m_token`) |

## Safe settings

- **One machine**: the defaults are enough, no network opens.
- **Several machines**: `Protocol::Mqtts`, with the certificate and the accounts of your broker. For Zenoh, use a private
  network or a VPN.
- **MQTT adapter**: `m_tls = true`, with `m_ca_file` when your own authority signed the broker. Without TLS, the password
  crosses the network in clear.
- **REST adapter**: give it a token, leave it on 127.0.0.1, and put a server in front that brings HTTPS (below). Without
  a token, it refuses to listen beyond the machine, unless `m_allow_anonymous` says so.
- **Agents that arrive**: list the types you accept in `EnvironmentConfig::m_accepted_agent_types`.
- **Nothing to administrate**: `EnvironmentConfig::m_admin = false`.

### HTTPS in front of a REST adapter

The adapter speaks HTTP: over a network, the token would be read on the way. A server on the same machine brings HTTPS
and passes the requests on. With [Caddy](https://caddyserver.com), which also gets the certificate:

```
agents.example.org {
	reverse_proxy 127.0.0.1:8080
}
```

The adapter keeps `m_host = "127.0.0.1"` and asks for its `m_token`, which the server passes on as it came. Read the
token from a file or a variable of your system, not from the code.

## Known limits

- Two people of the same network cannot be told apart, and no log says who did what.
- A member of a namespace may flood it: the boxes of the agents have no bound, as in ActressMAS.
- `rustls-webpki` 0.102.8 comes with `rumqttc` 0.25.1, in the Rust tools. It has five advisories. `rumqttc` uses it for
  an error type only; the certificates are checked by a corrected version. The weekly audit ignores these five
  by name.
- `zbus` 5.19.0 comes with AccessKit, which serves the screen readers, in the windows of the Rust tools under Linux. A
  message from another program of the session can cut the window off from D-Bus (RUSTSEC-2026-0724). No version of
  AccessKit takes the corrected `zbus` yet. The weekly audit ignores this advisory by name too, and fails on any other.
- Zenoh stays at 1.7.1: the versions from 1.9.0 to 1.10.2 bring `lz4_flex` 0.10.0 (RUSTSEC-2026-0041). The C library of 1.7.1 holds an
  affected version too. It is used when the compression of Zenoh is on, which this project never turns on.

More: the roles of the administration channel in [docs/ADMIN.md](docs/ADMIN.md), the adapters in
[docs/ADAPTERS.md](docs/ADAPTERS.md).
