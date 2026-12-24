# cam-console

The console of CPPActressMAS: a window that shows a running multi-agent system and drives it, through the
administration channel ([`docs/ADMIN.md`](../../docs/ADMIN.md)), as `cam` does. Its layout is the dashboard of the art
direction: the sections on the left, tiles, the environments as cards, the bar of the environment chosen, its agents,
the agent chosen on the right.

``` bash
cargo run --release --manifest-path tools/Cargo.toml -p cam-console -- -n my-simulation
```

To try it on a running system, the wanderers example ([`Examples/17-wanderers`](../../Examples/17-wanderers/README.md)) gives one: its host
runs four environments, `zone-1` to `zone-4`, of three wanderers each, in the namespace `wanderers`, until its standard input
closes. From the root of the repository, after a build with `-DBUILD_EXAMPLES=ON`, in two terminals:
``` bash
build/debug/Examples/Wanderers
```
``` bash
cargo run --release --manifest-path tools/Cargo.toml -p cam-console -- -n wanderers
```
Then pause `zone-1` and play it turn by turn, move `wanderer-2` to `zone-4`, add a `Wanderer` to `zone-2`: the window
of the wanderers (`cam-wanderers`) shows the same system as a map, where an agent moves by drag and drop.

| Section | What it shows |
|---|---|
| Overview | tiles (environments online and their processes, agents by state, messages received per second over the last minute, messages counted lost and where), the environments (agents by state, mode, turns per second or paused, losses, process), the bar of the environment chosen, its agents, searched by name |
| Environments | the environments, the bar and the counters of the transport of the one chosen |
| Agents | every agent of the namespace, searched by name |
| Diagnostic | the five checks of `cam doctor`, run on demand |

The agent chosen shows its type, its id (a button copies it), its environment, its process, its observables and its
saved state. The namespace is read once a second by a thread of its own, so the window never waits; a namespace typed
in the header is read at once. The field takes a namespace of the machine (`site`) or a URL, as `cam --url`
(`zenoh://host:7447/site`, `mqtt://broker/site`, `mqtts://`): the header then names the network read
(« Zenoh · tcp/10.0.0.2:7447 · site · 3 processus »). The rates (turns, messages per second) come from two readings,
never from one; a namespace that cannot be read shows why, and no figure. An environment held, paused or with no agent,
plays no turn: 0 turns per second, and « en pause » on its card when paused.

## Actions

Each action is a button, and each one is a command of `cam`. In the bar of the environment, the buttons are icons, so
that the bar holds on one line: their words show in their tooltip, and name them for a screen reader.

| Button | Where | What it does to the system | `cam` |
|---|---|---|---|
| Pause | the bar of the environment | no more turns; the environment still answers, takes its messages, serves its adapters | `cam env pause site` |
| Resume | the bar | the turns go on again | `cam env resume site` |
| One turn | the bar | plays one turn, then holds again | `cam env step site` |
| Add an agent… | the bar | a dialog: a type the program registered, a name, a saved state in JSON if wanted | `cam agent add site Display display-2` |
| Add an environment… | the bar | a dialog: a name; the program of the environment chosen creates it, if it creates any (its factory) | `cam env create site essai` |
| Stop the environment… | the bar | a dialog first, with its agents; the environment stops with them, which cannot be undone | `cam env stop essai` |
| Move to, Move | the agent panel | sends the agent to another environment of the namespace that accepts its type, as if it called `move()` | `cam agent move site display-1 labo` |
| Remove… | the agent panel | a dialog first; the agent stops and leaves at the turn boundary | `cam agent remove site display-1` |
| Message, JSON, Send | the agent panel | a message to the agent, a text or JSON, read in its `action()` | `cam msg send site display-1 hello` |

- A click goes to the reader thread, which asks the environment and reads the namespace again at once: the window never
  waits. The environment applies the action at its turn boundary, never during a turn.
- Until the outcome, the actions of that environment are grey, « Action en cours… » written beside them. The outcome
  is said at the top of the page, as `cam` says it, and announced to a screen reader without moving the focus; before
  the first action, that place says « Aucune action pour l'instant. » in grey, so that the page does not move.
- An agent moved stays chosen in its destination: it keeps its id. An agent removed is chosen no more.
- Removing asks first: Cancel has the focus, Escape or a click outside cancels. Adding reads the name and the JSON
  before anything is sent; what is wrong is said under its field. A message in JSON is read first too.
- From the machine, the console acts. Over a network (Zenoh, MQTT) the client only reads unless the environment opens
  the actions to it ([`docs/ADMIN.md`](../../docs/ADMIN.md)): the buttons are grey and the reason is written. A message
  is not an action: it goes all the same.

The theme (system, light, dark), the language (English at the first launch, or French) and what is read are kept from one launch to the next;
`-n <namespace>`, `--url <url>` and `--lang fr|en` override them for one launch (`CAM_URL` is for `cam`: the window keeps
its own setting). The command line reads as the one of `cam`: `--help`,
`--version`, and a line badly written says what is wrong in both languages, with the exit code 2.

Accessibility (WCAG 2.2, level AA): every control has a name and a role in the AccessKit tree, for the screen readers;
the section shown is the one selected; icons are drawn, never read; every pair of colours drawn passes its contrast
(4.5:1 for a text, 3:1 for a component), in both themes; the keyboard reaches every control in the order of reading, its
focus outlined, and stays in a dialog while it is open; every field has its label shown; an error is said in words under
its field; the outcome of an action is a polite live region; the window and its dialogs hold at 960 × 540 points, so a
Full HD screen at 200 % shows them whole.

| File | Role |
|---|---|
| `src/lib.rs` | The modules; no unsafe code |
| `src/main.rs` | The help and the version, then the window (eframe, OpenGL) |
| `src/command_line.rs` | The options of the command line, read here for the window of the wanderers too |
| `src/app.rs` | The window: the header, the sections, the pages, the bar of the environment, the agent panel and its actions, the dialogs, the outcome at the top; the settings kept; a choice or an action sent to the reader thread |
| `src/model.rs` | The view model, without a window: from the successive readings, the tiles, the cards, the agents filtered and sorted, the agent panel; what each button can do or why not, the destinations of an agent, a name or a JSON read before it is sent; numbers, counts and errors said in French or English |
| `src/reader.rs` | The reader thread: it owns the administration client, reads the namespace once a period (between the starts of two readings), hands each reading to the window and tells its survey, which may wake the window; a namespace or a selection changed is read at once; an action is asked, its outcome handed back, the namespace read again at once; the commands already waiting are all made before that reading, so that a burst of messages costs one reading |
| `src/theme.rs` | The tokens of [`tools/theme/tokens.json`](../theme/README.md), the contrast of two colours, the pairs drawn |
| `src/style.rs` | The tokens turned into the style of egui: colours of both themes, spacing, text sizes, fonts, the focus outline |
| `src/icons.rs` | The icons of the Lucide font, by name and code point |
| `assets/fonts/` | Inter, JetBrains Mono and Lucide, embedded, with their licences ([its README](assets/fonts/README.md)) |
| `tests/window.rs` | The window driven without a screen, its accessibility tree read: the parts and their names, the sizes, the header, the tiles, the cards, the choices and the actions sent to the reader, the confirmations, the errors under their fields, the grey buttons and why, the outcome announced, Tab in the order of reading, the settings kept, the errors and the counts said in each language, the window in English without a French word, the check box drawn square, not round as a radio button |
| `tests/host.rs` | The reader, the view model and the window against the C++ admin host (`CAM_ADMIN_HOST`, ignored without it): read, then driven (paused, turns, an agent moved, removed, added), and over Zenoh, read only but for a message |
| `tests/cli.rs` | The command line as a user runs it: a line badly written said in English, or in French with `--lang fr`, with the exit code 2; the help in English unless French is asked |
| `tests/fixtures/` | A site in two readings, and the C++ admin host started in a private rendezvous folder |
| `examples/captures.rs` | The captures of every page, drawn by wgpu, in light and dark, in French and English, at 1440 × 900 and 960 × 540; given the C++ admin host, the window that reads it |

``` bash
cargo run --manifest-path tools/Cargo.toml -p cam-console --example captures -- <folder> [build/debug/tests/rust/cam_admin_host]
```
