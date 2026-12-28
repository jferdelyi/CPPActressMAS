# cam-wanderers

The window of the example [17-wanderers](../README.md): it draws the environments of a running system as zones, their
agents as dots, and moves an agent by drag and drop. Start the program `Wanderers` first, then:

``` bash
cargo run --release --manifest-path tools/Cargo.toml -p cam-wanderers
```

| Option | What it does |
|---|---|
| `-n <namespace>` | the namespace to read, `wanderers` by default |
| `--url <url>` | a system over a network, such as `zenoh://127.0.0.1:7447/wanderers` |
| `--lang fr`, `--lang en` | the language, English by default |

## With the mouse, or without

| To | Do |
|---|---|
| hold a wanderer | leave the pointer on it; it walks on half a second after you leave |
| move it | drag it to another zone; the zones that accept it say "Drop here" |
| move it with the keyboard | Tab to its dot, Enter, then "Move to" and "Move" in the panel |
| add or remove a wanderer | "Add a wanderer" on a zone; "Remove…" on an agent |
| let them cross the zones | "Open the walls"; it holds for the wanderers present, not for those added later |
| add or stop a zone | "Add a zone"; "Stop the zone…", which stops its agents too |
| stop the picture, not the system | "Freeze the display" |

A drop that cannot be done sends nothing, and the banner says why. Removing, stopping and loading ask first.

## Save a scene

"Save" writes the zones and their agents to a file; "Load…" replaces the agents of the zones that the file names, and
creates the zones that are missing. `Wanderers --scenario <file>` starts from it.

``` json
{
  "cam-scenario": 1,
  "environments": [
    {"name": "zone-1", "agents": [
      {"name": "wanderer-1", "type": "Wanderer", "saved_state": {"x": 0.42, "y": 0.6, "heading": 1.2, "walls": "open"}}
    ]},
    {"name": "zone-2", "agents": []}
  ]
}
```

- `saved_state` is what `save_state()` gives. Nothing here belongs to the wanderers: another system is saved the same way.
- The zones pause while the window saves or loads, so that no agent is missed on its way from one to the other.
- Not kept: the ids, the settings of the environments, and an agent whose type or state is unknown.
- A zone that the file does not name is left alone.

## Over a network

``` bash
build/debug/Examples/Wanderers wanderers zenoh 7447
cargo run --release --manifest-path tools/Cargo.toml -p cam-wanderers -- --url zenoh://127.0.0.1:7447/wanderers
```

Over a network, a tool only reads, unless the environment lets it act ([docs/ADMIN.md](../../../docs/ADMIN.md)). The dots
walk, the buttons are grey, and a save is made without a pause: an agent on its way may be missing. Holding a
wanderer and opening the walls are actions too: the box is grey, and the pointer stops no one.

## What it sends to the agents

| Message | When |
|---|---|
| `{"place": {"x": 0.8, "y": 0.25}}` | a wanderer was dropped there |
| `{"hold": {"x": 0.42, "y": 0.6}}` | the pointer is on it, at each reading |
| `{"walls": "open"}` or `"closed"` | the box of the walls changed |

Everything else goes through the administration channel: move, add, remove, create, stop, pause.

## Accessibility

Made for WCAG 2.2, level AA. Every zone and every dot has a name, and the keyboard reaches them all. Dragging has its
equivalent in the panel. The targets are 24 points at least, and an agent on its way is a hollow ring, not only another
colour. The banner is read out without moving the focus.

## Files

| File | What it holds |
|---|---|
| `src/main.rs` | the command line, then the window |
| `src/app.rs` | the window: the map, the panel, the dialogs |
| `src/scene.rs` | the map without its window: the grid, the places, what a drop does |
| `src/scenario.rs` | the file of a scene, saved and loaded step by step |
| `tests/` | the scene, the file, the command line, the window without a screen, and the window against `Wanderers` |
| `examples/captures.rs` | draws the captures of the window |

The reading of the system, the actions, the theme and the icons are those of [the console](../../../tools/cam-console/README.md).

``` bash
cargo test --manifest-path tools/Cargo.toml -p cam-wanderers   # without a screen nor a C++ program
ctest --preset debug -R rust.cam                               # against the C++ program
cargo run --manifest-path tools/Cargo.toml -p cam-wanderers --example wanderers-captures -- <folder> build/debug/Examples/Wanderers
```

## Not yet

- The dots move by steps, about sixteen a second: the positions are read, not pushed.
- The name of the file is typed, not chosen in a dialog of the system.
- The walls open for every wanderer at once.
