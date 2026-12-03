# cam

The command line of CPPActressMAS: look at a running multi-agent system without writing code, through the administration
channel ([`docs/ADMIN.md`](../../docs/ADMIN.md)). Read only for now. Its commands follow `ros2`: a noun then a verb, and
a `doctor`.

| Command | What it shows |
|---|---|
| `cam env list` | the environments of the namespace: name, number of agents, id (`-v`: node, envelope version); clients, this command among them, are not environments and are left out |
| `cam env info <env>` | one environment: namespace, node, mode, turn boundaries, agents (`-v`: the counters of its transport) |
| `cam agent list <env>` | its agents: name, type, state, id |
| `cam agent info <env> <agent>` | one agent: its observables, its saved state |
| `cam doctor` | five checks (rendezvous folder, sockets, links, envelope versions, administration), each ok, a warning or an error with what to do; warnings do not fail; `--report` adds what a request for help needs |

`<env>` is a name, an id or the start of an id; `<agent>` a name or an id. Options, anywhere on the line: `-n` or
`--namespace` (default `default`), `--url <url>` (the network, default `CAM_URL`), `-v` or `--verbose`, `--json` (the raw answer, on one line), `--timeout <ms>` (2000),
`--lang fr|en` (French by default). Exit codes: 0 success, 1 failure, 2 a command badly written.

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
| `src/commands.rs` | `env list`, `env info`, `agent list`, `agent info`: join, discover, ask, lay out; the errors said in the language asked |
| `src/doctor.rs` | `cam doctor`: the findings of `cam_protocol::doctor` said in the language asked, and its report |
| `src/output.rs` | Tables, labelled lines, the words of the protocol translated (states, modes) |
| `src/text.rs` | Every text in French and in English |
| `tests/cli.rs` | The program as a user runs it: output and exit code, with and without the C++ admin host (`CAM_ADMIN_HOST`); no client listed, a console or a C++ client running beside the environment |

Without a URL, on the loopback of the machine (macOS, Linux, Windows): it reaches the environments of the namespace on
this machine, in its rendezvous folder (`CAM_LOCAL_DIR` to change it). With `--url` (or `CAM_URL`), through the network
of a C++ program: `zenoh://host:7447/<namespace>`, `mqtt://broker:1883/<namespace>`, `mqtts://` ([`docs/PROTOCOL.md`](../../docs/PROTOCOL.md)).
The namespace comes from `-n`, otherwise from the URL; `cam doctor` then checks the network joined in place of the
folder and the sockets.

```
$ cam --url zenoh://10.0.0.2:7447/site env list
```
