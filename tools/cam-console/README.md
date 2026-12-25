# cam-console

The console: a window that shows a running system and drives it.

![The console: the environments of a running system, their agents, and one agent in detail](../../docs/images/console.png)

## Try it

Two terminals. An example that runs, then the console:

``` bash
build/core/Examples/Wanderers
```

``` bash
cargo run --release --manifest-path tools/Cargo.toml -p cam-console -- -n wanderers
```

Pause `zone-1`, play it turn by turn, move `wanderer-2` to `zone-4`, add a `Wanderer` to `zone-2`.

## What it shows

| Section | What you find there |
|---|---|
| Overview | the figures of the namespace, its environments, and the agents of the one you chose |
| Environments | each one, with the counters of its connection |
| Agents | every agent of the namespace, by name |
| Diagnostic | the checks of `cam doctor` |

Choose an agent to see its type, its observables and its saved state. The namespace is read once a second. The field at
the top takes a namespace, or the URL of a network: `zenoh://10.0.0.2:7447/site`.

## What it does

| Button | What it does | The same with `cam` |
|---|---|---|
| Pause, Resume, One turn | holds the turns, lets them go on, plays one | `cam env pause`, `resume`, `step` |
| Add an agent… | a type, a name, a state if you want | `cam agent add` |
| Add an environment… | asks the program for a new one | `cam env create` |
| Stop the environment… | stops it with its agents | `cam env stop` |
| Move | sends the agent to another environment | `cam agent move` |
| Remove… | removes the agent | `cam agent remove` |
| Send | a message to the agent, a text or JSON | `cam msg send` |

- Stopping and removing ask first. What an action did is said at the top of the page.
- Over a network, the buttons are grey unless the environment opens the actions ([docs/ADMIN.md](../../docs/ADMIN.md)). A message
  goes through all the same.
- The theme, the language and the namespace are kept from one launch to the next. `-n`, `--url` and `--lang fr|en`
  override them once.

## Accessibility

Made for WCAG 2.2, level AA. Every control has a name for a screen reader, and the keyboard reaches them all. The
contrasts are tested in both themes. The window holds at 960 × 540 points.

## Files

| File | What it holds |
|---|---|
| `src/main.rs`, `src/command_line.rs` | the start, the options |
| `src/app.rs` | the window: its pages, its panel, its dialogs |
| `src/model.rs` | what each part shows, computed without a window |
| `src/reader.rs` | the thread that reads the system and asks the actions: the window never waits |
| `src/theme.rs`, `src/style.rs`, `src/icons.rs` | the [theme](../theme/README.md), and the icons |
| `assets/fonts/` | the [fonts](assets/fonts/README.md) |
| `tests/` | the window without a screen, then against a C++ program |
| `examples/captures.rs` | draws the captures of every page |

``` bash
cargo run --manifest-path tools/Cargo.toml -p cam-console --example captures -- <folder> [build/debug/tests/rust/cam_admin_host]
```
