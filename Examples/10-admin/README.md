# 10 · admin: a running system, read from outside

Every environment answers the requests of its administration channel at its turn boundary, without disturbing its
agents ([docs/ADMIN.md](../../docs/ADMIN.md)). A site of three sensors runs on its own thread. A client
(`cam::Client`), a member of the namespace that hosts no agent, waits until it sees the site, then asks it for its
environment, its agents with what they show, and the saved state of one sensor. Then the program stops the site.

The site opens itself to the machine (`Protocol::Loopback`) in the namespace `admin-example`: the client meets it there,
and so does the tool `cam`. The same requests reach an environment of another process, or of another machine through a network.

`Admin serve` keeps the site running, to read it from another terminal with the tool `cam`
([tools/cam](../../tools/cam/README.md)), which sends the same requests.

## Run it

``` bash
cmake --preset debug
cmake --build --preset debug --target Admin
build/debug/Examples/Admin
```

With the tool `cam`, built by the Rust tests in `tools/target/debug/cam`:

``` bash
build/debug/Examples/Admin serve
cam -n admin-example env list
cam -n admin-example agent list site
```

`Ctrl-C` stops the site.

## What you see

```
environment site: parallel, 3 agents
  sensor-1, alive, observables {"celsius":20.5}
  sensor-2, alive, observables {"celsius":21.5}
  sensor-3, alive, observables {"celsius":22.5}
sensor-1 saved {"celsius":20.5}
```

And with `cam`, the ids change from one run to the next:

```
NAME  AGENTS  ID
site  3       87f8711c-f7ba-46c6-b04f-3b81a509ebda

NAME      TYPE  STATE  ID
sensor-1  ·     alive  qkquJEQ60lsDvHd
sensor-2  ·     alive  ZHFO76Bj5GgbGds
sensor-3  ·     alive  SdFPcsoaPcapl29
```

## What it uses

| Function | Header | Role here |
|---|---|---|
| `NetworkConfig` | `CPPActressMAS/NetworkConfig.h` | The protocol and the namespace where the site and the client meet |
| `Client(network, endpoint)` | `CPPActressMAS/Client.h` | Joins the namespace without hosting an agent, and leaves it when destroyed |
| `Client::wait_for_environment(name, delay)` | `CPPActressMAS/Client.h` | The id of the site, once the client sees it |
| `Client::ask_environment(id, request, timeout)` | `CPPActressMAS/Client.h` | One request of the administration channel, and its answer |
| `Agent::show(view)`, `Agent::save_state()` | `CPPActressMAS/Agent.h` | What the requests read of a sensor |

Its test, `examples.Admin.approval`, compares its output with
[`tests/examples/expected/Admin.txt`](../tests/examples/expected/Admin.txt).
