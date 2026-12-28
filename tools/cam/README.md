# cam

The command line: look at a running system and act on it, without writing code. A noun, then a verb.

``` console
$ cam -n demo agent list site
NAME      TYPE  STATE  ID
sensor-1  ·     alive  dlsP9q2D7eicYmd
sensor-2  ·     alive  6LDLnDr4O2FdRZR
$ cam env pause site
Paused: site.
$ cam agent move site display-1 labo
On its way: display-1 from "site" to "labo".
$ cam msg send labo display-1 hello
Sent to display-1 in "labo".
```

## Read

| Command | What it shows |
|---|---|
| `cam env list` | the environments of the namespace |
| `cam env info <env>` | one of them, and what you may do there; `-v` adds its counters |
| `cam type list <env>` | the types of agents it accepts |
| `cam agent list <env>` | its agents |
| `cam agent info <env> <agent>` | one agent: its observables, its saved state |
| `cam doctor` | five checks, with what to do about each problem; `--report` to ask for help |

## Act

| Command | What it does |
|---|---|
| `cam env pause <env>`, `resume <env>` | holds the turns, lets them go on |
| `cam env step <env> [n]` | plays `n` turns, one by default, then holds again |
| `cam env create <env> <name>` | asks the program of `<env>` for a new environment |
| `cam env stop <env>` | stops it with its agents; **it cannot be undone** |
| `cam agent add <env> <type> <name> [--state <json>]` | adds an agent |
| `cam agent remove <env> <agent>` | removes one |
| `cam agent move <env> <agent> <destination>` | moves one to another environment |
| `cam msg send <env> <agent> <content> [--as-json]` | gives a message to an agent, without waiting for its reply |

On the same machine, you may act. Over a network you only read, until the environment opens it
([docs/ADMIN.md](../../docs/ADMIN.md)). Sending a message is an action too.

## Options

An environment is a name, an id or the start of an id; an agent, a name or an id.

| Option | What it does |
|---|---|
| `-n`, `--namespace <name>` | the namespace, `default` by default |
| `--url <url>` | a system over a network, such as `zenoh://10.0.0.2:7447/site`; `CAM_URL` too; [with certificates](../../docs/CERTIFICATES.md), end it with `?ca=ca.crt&cert=me.crt&key=me.key` |
| `--json` | the raw answer, on one line |
| `--timeout <ms>` | how long to wait, 2000 by default |
| `--lang fr`, `--lang en` | the language, English by default |
| `-v`, `--verbose` | more details |
| `--` | ends the options, before a content that starts with a dash |

It exits with 0 when it worked, 1 when it failed, 2 when the command is badly written: nothing was sent then.

Windows PowerShell 5.1 drops the double quotes of a JSON: write them `\"` there.

## Files

| File | What it holds |
|---|---|
| `src/cli.rs` | reads the command line |
| `src/commands.rs` | asks and shows the answer |
| `src/doctor.rs` | `cam doctor` |
| `src/output.rs`, `src/text.rs` | the tables; every text, in English and in French |
| `tests/cli.rs` | the program as you run it, with and without a C++ program |
