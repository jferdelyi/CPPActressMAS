# cam

The command line of CPPActressMAS: look at and drive a running multi-agent system without writing code, through the
administration channel ([`docs/ADMIN.md`](../../docs/ADMIN.md)). Its commands follow `ros2`: a noun then a verb, and a
`doctor`.

| Command | What it does |
|---|---|
| `cam env list` | the environments of the namespace: name, number of agents, id (`-v`: node, envelope version); clients, this command among them, are not environments and are left out |
| `cam env info <env>` | one environment: namespace, node, mode, turn boundaries, agents, paused or not, the role of `cam` there (`-v`: the counters of its transport) |
| `cam env pause <env>` | no more turns; the environment still answers, takes its messages and serves its adapters |
| `cam env resume <env>` | the turns go on again |
| `cam env step <env> [n]` | `n` turns (1 by default, at most 2147483647), then paused again |
| `cam type list <env>` | the agent types the environment accepts: those `agent add` builds and a migration brings |
| `cam agent list <env>` | its agents: name, type, state, id |
| `cam agent info <env> <agent>` | one agent: its observables, its saved state |
| `cam agent add <env> <type> <name> [--state <json>]` | an agent of a type, built from its name; `--state` goes to its `load_state()`; it gives the id of the agent |
| `cam agent remove <env> <agent>` | the agent stops at once and is destroyed at the turn boundary |
| `cam agent move <env> <agent> <destination>` | the agent moves to another environment of the namespace, as if it called `move()` itself |
| `cam msg send <env> <agent> <content> [--as-json]` | a message to the agent, as a text, or as JSON with `--as-json`; nothing is awaited |
| `cam doctor` | five checks (rendezvous folder, sockets, links, envelope versions, administration), each ok, a warning or an error with what to do; warnings do not fail; `--report` adds what a request for help needs |

`<env>` and `<destination>` are a name, an id or the start of an id; `<agent>` a name or an id. Options, anywhere on the
line: `-n` or `--namespace` (default `default`), `--url <url>` (the network, default `CAM_URL`), `-v` or `--verbose`,
`--json` (the raw answer, on one line), `--timeout <ms>` (2000), `--lang fr|en` (French by default), `--state <json>`
(with `agent add`), `--as-json` (with `msg send`); `--` ends the options, for a content that starts with a dash. Exit
codes: 0 success, 1 failure (an environment or an agent unknown, an action refused, no answer in time), 2 a command
badly written, said before anything is sent (a JSON that does not parse, a number of turns out of bounds).

An action (pause, resume, turns, add, remove, move) needs the role `act` in the environment: from the machine it has it
by default; over a network it is refused, until the environment opens the network to act (`EnvironmentConfig::m_admin_rights`,
[`docs/ADMIN.md`](../../docs/ADMIN.md)). `cam env info` says the role. A message is not an action: any member of the
namespace may send one.

```
$ cam env pause site
En pause : site.
$ cam env step site 3
site : 3 tours, puis en pause.
$ cam agent move site display-1 labo
En route : display-1 de « site » vers « labo ».
$ cam msg send labo display-1 bonjour
Envoyé à display-1 dans « labo ».
$ cam env resume site
Repris : site.
$ cam --url zenoh://10.0.0.2:7447/site env pause site
cam : « site » refuse pause : ce client n'a que le rôle lecture. Une action se fait depuis la machine, ou sur un réseau que l'environnement ouvre en action (docs/ADMIN.md).
```

A JSON on the command line keeps its quotes in a POSIX shell and in PowerShell 7.3 or later:
`cam agent add site Display display-2 --state '{"last":"hi"}'`. Windows PowerShell 5.1 drops the double quotes of an
argument given to a program: write them `\"` there, `--state '{\"last\":\"hi\"}'`.

```
$ cam -n demo agent list site
NOM       TYPE  ÉTAT    ID
sensor-1  ·     vivant  dlsP9q2D7eicYmd
sensor-2  ·     vivant  6LDLnDr4O2FdRZR
sensor-3  ·     vivant  1AFpA5JZWef1gBO
```

| File | Role |
|---|---|
| `src/main.rs` | Reads the command line, runs the command, sets the exit code |
| `src/cli.rs` | The commands and the options; a badly written line says what is wrong in both languages |
| `src/commands.rs` | The commands but `doctor`: join, discover, ask (the requests of `cam_protocol::request`), or send a message, then lay out; each refusal of the channel said in the language asked, with what to do |
| `src/doctor.rs` | `cam doctor`: the findings of `cam_protocol::doctor` said in the language asked, and its report |
| `src/output.rs` | Tables, labelled lines, the words of the protocol translated (states, modes, roles, yes or no) |
| `src/text.rs` | Every text in French and in English |
| `tests/cli.rs` | The program as a user runs it: output and exit code, with and without the C++ admin host (`CAM_ADMIN_HOST`); no client listed, a console or a C++ client running beside the environment; each action and its refusals, a message as a text and as JSON, an action refused over Zenoh and MQTT while a message goes through |

Without a URL, on the loopback of the machine (macOS, Linux, Windows): it reaches the environments of the namespace on
this machine, in its rendezvous folder (`CAM_LOCAL_DIR` to change it). With `--url` (or `CAM_URL`), through the network
of a C++ program: `zenoh://host:7447/<namespace>`, `mqtt://broker:1883/<namespace>`, `mqtts://` ([`docs/PROTOCOL.md`](../../docs/PROTOCOL.md)).
The namespace comes from `-n`, otherwise from the URL; `cam doctor` then checks the network joined in place of the
folder and the sockets.

```
$ cam --url zenoh://10.0.0.2:7447/site env list
```
