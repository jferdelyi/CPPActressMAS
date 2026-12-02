# cam-console

The console of CPPActressMAS: a window that shows a running multi-agent system, read only, through the administration
channel ([`docs/ADMIN.md`](../../docs/ADMIN.md)). Its layout is the dashboard of the art direction: the sections on the
left, tiles, the environments as cards, the agents of the environment chosen, the agent chosen on the right.

``` bash
cargo run --release --manifest-path tools/Cargo.toml -p cam-console -- -n my-simulation
```

| Section | What it shows |
|---|---|
| Overview | tiles (environments online and their processes, agents by state, messages received per second over the last minute, messages counted lost and where), the environments (agents by state, mode, turns per second, losses, process), the agents of the environment chosen, searched by name |
| Environments | the environments, the counters of the transport of the one chosen |
| Agents | every agent of the namespace, searched by name |
| Diagnostic | the five checks of `cam doctor`, run on demand |

The agent chosen shows its type, its id (a button copies it), its environment, its process, its observables and its
saved state. The namespace is read once a second by a thread of its own, so the window never waits; a namespace typed
in the header is read at once. The field takes a namespace of the machine (`site`) or a URL, as `cam --url`
(`zenoh://host:7447/site`, `mqtt://broker/site`, `mqtts://`): the header then names the network read
(« Zenoh · tcp/10.0.0.2:7447 · site · 3 processus »). The rates (turns, messages per second) come from two readings,
never from one; a namespace that cannot be read shows why, and no figure.

The theme (system, light, dark), the language (French, English) and what is read are kept from one launch to the next;
`-n <namespace>`, `--url <url>` and `--lang fr|en` override them for one launch (`CAM_URL` is for `cam`: the window keeps
its own setting). The command line reads as the one of `cam`: `--help`,
`--version`, and a line badly written says what is wrong in both languages, with the exit code 2.

Accessibility (WCAG 2.2, level AA): every control has a name and a role in the AccessKit tree, for the screen readers;
the section shown is the one selected; icons are drawn, never read; every pair of colours drawn passes its contrast
(4.5:1 for a text, 3:1 for a component), in both themes; the keyboard reaches every control, its focus outlined; the
window holds at 960 × 540 points, so a Full HD screen at 200 % shows it whole.

| File | Role |
|---|---|
| `src/lib.rs` | The modules; no unsafe code |
| `src/main.rs` | The command line, then the window (eframe, OpenGL) |
| `src/app.rs` | The window: the header, the sections, the pages, the agent panel; the settings kept; a choice sent to the reader thread |
| `src/model.rs` | The view model, without a window: from the successive readings, the tiles, the cards, the agents filtered and sorted, the agent panel; numbers, counts and errors said in French or English |
| `src/reader.rs` | The reader thread: it owns the administration client, reads the namespace once a period, hands each reading to the window; a namespace or a selection changed is read at once |
| `src/theme.rs` | The tokens of [`tools/theme/tokens.json`](../theme/README.md), the contrast of two colours, the pairs drawn |
| `src/style.rs` | The tokens turned into the style of egui: colours of both themes, spacing, text sizes, fonts, the focus outline |
| `src/icons.rs` | The icons of the Lucide font, by name and code point |
| `assets/fonts/` | Inter, JetBrains Mono and Lucide, embedded, with their licences ([its README](assets/fonts/README.md)) |
| `tests/window.rs` | The window driven without a screen, its accessibility tree read: the parts and their names, the sizes, the header, the tiles, the cards, the choices sent to the reader, the settings kept, the errors and the counts said in each language, the window in English without a French word |
| `tests/host.rs` | The reader, the view model and the window against the C++ admin host (`CAM_ADMIN_HOST`, ignored without it) |
| `tests/fixtures/` | A site in two readings, and the C++ admin host started in a private rendezvous folder |
| `examples/captures.rs` | The captures of every page, drawn by wgpu, in light and dark, in French and English, at 1440 × 900 and 960 × 540; given the C++ admin host, the window that reads it |

``` bash
cargo run --manifest-path tools/Cargo.toml -p cam-console --example captures -- <folder> [build/debug/tests/rust/cam_admin_host]
```
