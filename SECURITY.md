# Security

**By default, nothing leaves your machine.** This page says what to do before you open more, then what protects what.
CPPActressMAS is under development: no version is supported yet, fixes go to `main`.

## Report a vulnerability

Use **Report a vulnerability** in the Security tab of the repository on GitHub. The report stays private. Please do not
open a public issue for it.

## What to do

| You want | Do this |
|---|---|
| one program, or several on one machine | nothing |
| several machines | **give each one a certificate**: [five minutes](docs/CERTIFICATES.md), then Zenoh or `Protocol::Mqtts` |
| a REST adapter for other machines | `m_certificate_file` and `m_key_file` for HTTPS, then `m_token` or `m_client_ca_file` to know who asks |
| an MQTT adapter | `m_tls = true`, with `m_ca_file` if your own authority signed the broker |
| agents that arrive from elsewhere | register the types you expect, and no more: `register_agent_type<T>()` |
| no tool at all | `EnvironmentConfig::m_admin = false` |

Read passwords and tokens from a file or a variable of your system, never from the code. Put none in what an agent shows
or saves: the administration channel reads both.

## What each one may do

| Who | By default | To change it |
|---|---|---|
| your user, on this machine | everything | `m_admin_rights.m_machine` |
| another user of this machine | nothing, but the REST adapter: any program may call 127.0.0.1 | `m_token` |
| a web page open in your browser | nothing: the REST adapter refuses it (403) | `m_token` |
| who joins the namespace over a network | the requests you declared, the agents you made public, reading the administration channel | `m_admin_rights.m_network`, certificates |
| a bus, through an adapter | the requests its routes name | its routes, and the role given to `attach()` |

- **An agent is private, unless you open it** with `make_public` ([06-ask](Examples/06-ask/README.md)). The outside makes
  the requests you declared; anything else is refused, and counted.
- **A public agent receives anything from anyone who joins**: check what it reads, as with any input.
- **No agent arrives from a network** until its type is registered.
- **A namespace is not a password.** Without certificates, whoever finds the address joins, and may even pass for an
  environment: agents of environments that are linked write to each other.

## What is encrypted

| Path | Encrypted | Who is checked |
|---|---|---|
| between the programs of a machine | no: local sockets | the system lets in one user only |
| Zenoh | with the three certificate files | both sides, by the authority |
| MQTT, transport and adapter | with `Protocol::Mqtts`, with `m_tls` | the broker by its certificate; you by a password or a certificate |
| REST | with a certificate | who asks, by a token or a certificate |
| ActressMAS in C# | never: its server cannot | nobody; it listens on its own machine only |

- A missing or wrong certificate is an error. **Nothing falls back to a link in clear.**
- A token sent over HTTP can be read on the way: beyond the machine, use HTTPS.
- HTTPS was not tried under Windows, where it is off (`CAM_ADAPTER_REST_TLS`). A server in front, such as
  [Caddy](https://caddyserver.com), brings it: it forwards to `127.0.0.1:8080`, and the token goes through.
- Without an address to listen on, a Zenoh program whose meeting point is this machine is reached from this machine only.

## Known vulnerabilities

Every Monday, and whenever a crate changes, the Rust tools are checked against the RustSec database. Any vulnerability
fails the check but these six, that we follow by name:

| Where | How many | What it does here | Waiting for |
|---|---|---|---|
| `rustls-webpki` 0.102.8, brought by `rumqttc` 0.25.1 | 5 | nothing: `rumqttc` takes an error type from it; a corrected version checks the certificates | a `rumqttc` that leaves it |
| `zbus` 5.19.0, brought by AccessKit, for the screen readers under Linux | 1 (RUSTSEC-2026-0724) | another program of your session may cut a window of the tools off from the screen readers | an AccessKit that takes the corrected one |

The C++ libraries have no such weekly check. Their versions are pinned in [docs/DEPENDENCIES.md](docs/DEPENDENCIES.md).

**Why Zenoh stays at 1.7.1.** The versions from 1.9.0 to 1.10.2 bring `lz4_flex` 0.10.0, which has a vulnerability
(RUSTSEC-2026-0041). The C library of 1.7.1 holds an affected version too, but only uses it to compress, which this
project never turns on.

## Known limits

- **A private agent is closed, not secret.** An environment announces the id and the name of its agents to the whole
  namespace, for the linked environments to find them: a program that reads the network sees them. Put nothing
  confidential in a name.
- **Two people with a certificate of the same authority cannot be told apart**, and no log says who did what.
- **Who may join may flood**: the box of an agent has no bound, as in ActressMAS.
- **An agent in C# that moves to a container in C++ is lost**: [what works with the C#](docs/NETWORK.md#with-a-system-in-c).

More: [the administration](docs/ADMIN.md), [the adapters](docs/ADAPTERS.md).
