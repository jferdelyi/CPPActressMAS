# 17 · wanderers: a window joined from outside

A live demo of the tools, without a C# original: wandering agents in four environments, drawn in a window and moved
from one environment to another by drag and drop, or crossing by themselves once their walls are open. The window runs
no agent: the behaviour of an agent is C++ code, so
the agents live in a host program, and the window is a client of the namespace, as the console is. It reads and acts
through the administration channel ([`docs/ADMIN.md`](../../docs/ADMIN.md)).

| Part | What it is |
|---|---|
| `Wanderers.cpp` | `Wanderers`, the host, in C++: four environments of one program, `zone-1` to `zone-4`, three wanderers each, in a grid of 2 × 2 (`zone-1` and `zone-2` on top); or, from a scenario file, its environments and their wanderers. A wanderer walks in its square (x and y from 0 to 1), a step per turn, turning a little at random and bouncing on the sides. It publishes its position as the observables `x` and `y`, and its walls as `walls`; its state (x, y, heading, walls) travels with it, so a wanderer moved goes on from the same place in its new environment. It takes three messages: `{"place": {"x": 0.8, "y": 0.25}}` puts it there (what the window sends where it was dropped); `{"hold": {"x": 0.4, "y": 0.6}}` puts it there and keeps it still until half a second after the last one; `{"walls": "open"}` or `"closed"`: walls open, a wanderer that reaches a side giving onto another zone moves there by itself and comes in on the facing side, with the same heading; the outer sides stay walls. Each zone knows its neighbours (the data `neighbours` of its environment), in the grid the window draws: the zones in the order of their names, row by row, as many columns as rows or one more. `Wanderer` is a registered type: a tool adds more. The host gives each zone a factory (`set_environment_factory`): a tool creates a zone (the action create, `docs/ADMIN.md`), empty, with the same settings; a zone stopped (the action stop) ends with its agents and leaves; the neighbours follow |
| [`cam-wanderers/`](cam-wanderers) | `cam-wanderers`, the window, in Rust, a member of the Cargo workspace of [`tools/`](../../tools/README.md): the environments as zones in a grid, each agent as a dot at its position; a dot dragged to another zone moves the agent there; a wanderer lands at the point where it was dropped, in another zone or in its own; a wanderer under the pointer is held where the pointer found it; the box "Open the walls" opens or closes the walls of every wanderer; "Add a zone" and "Stop the zone…" create and stop a zone; "Save" writes what runs to a scenario file, "Load…" puts it back |

```text
Wanderers (C++): zone-1 to zone-4, three wanderers each
   a step per turn, 50 ms between two turns; x and y published as observables
        |  the administration channel, on the loopback of the machine
cam-wanderers (Rust): reads the agents and their observables about sixteen times a second, draws each reading as it comes
   a drop on another zone is the action move, then the point of the drop sent to the wanderer; in its own zone, the
   point only; "Add a wanderer" is the action add; "Add a zone" is the action create, asked of the first zone that
   acts; "Stop the zone…" is the action stop
   at each reading, {"hold": ...} to the wanderer under the pointer; the box, {"walls": ...} to every wanderer
   "Save": pause the zones that run, read the state of each agent (the action agent), write the file, resume them;
   "Load…": create the zones of the file missing here, pause, remove the agents of the zones of the file, add those
   of the file with their states, resume
```

## Build

From the root of the repository:
``` bash
cmake -S . -B build/debug -DBUILD_EXAMPLES=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build build/debug --target Wanderers                         # build/debug/Examples/Wanderers
cargo build --release --manifest-path tools/Cargo.toml -p cam-wanderers     # tools/target/release/cam-wanderers; Rust 1.100 or later
```

## Try it

Two terminals, from the root of the repository. The host first; it says `ready`, then runs until its standard input
closes:
``` bash
build/debug/Examples/Wanderers
```
Then the window, on the namespace `wanderers` of the host (in English; `--lang fr` for French):
``` bash
cargo run --release --manifest-path tools/Cargo.toml -p cam-wanderers
```

1. Four squares, `zone-1` to `zone-4`, and twelve dots that walk.
2. Leave the pointer on `wanderer-2` in `zone-1`: it stops, in the window and in `Wanderers`. Take the pointer away:
   half a second later it walks on, from the same place.
3. Catch `wanderer-2` and carry it over `zone-4`: the zones that take its type are outlined and say "Drop here". Drop
   it: the banner says `On its way: wanderer-2 from "zone-1" to "zone-4".`, and the dot stays where it was dropped, in
   `zone-4`, as long as the pointer is on it; then it walks on from there. Dropped in its own zone, a wanderer jumps to
   that point too.
4. Without a mouse: Tab to the dot `wanderer-2, zone-1` (every zone and every dot is a control, named by what it holds),
   Enter chooses it; in the panel on the right, "Move to" `zone-4`, then "Move". The same move, without a point: the
   wanderer goes on from its own place in its new square.
5. Choose `zone-2`, then "Add a wanderer": a new dot, `wanderer-13` unless another name is typed.
6. "Remove…" on the agent chosen removes it, once confirmed. "Freeze the display" stops the map; the system runs on.
7. Tick "Open the walls" at the top of the panel: a wanderer that reaches a side between two zones goes on into the
   next one, on the facing side, and the counts of the zones move; the outer sides send them back. A wanderer added
   now has its walls closed: the box shows a dash and "Open for 13 wanderers out of 14.", and a click sets them all
   alike. Untick it: they stay where they are, between walls again.

A drop that cannot be done sends nothing, and the banner says why: a zone whose program did not register the type of
the agent is not outlined and refuses it; an agent already on its way is refused; a window that may only read moves
no agent. In its own zone, an agent of another type stays where it is, and a wanderer is sent its point even by a
window that may only read: that is a message, not an action of the channel.

To end the host, close its input: Ctrl-D (under Windows, Ctrl-Z then Enter). It stops its four environments and prints
the wanderers of each zone, the messages its transport refused or lost, its failed moves, and the wanderers that left
it without the proof that they started elsewhere; after the steps above without step 7:
```text
zone-1: 2 wanderers, rejected 0 lost 0, failed 0, unconfirmed 0
zone-2: 4 wanderers, rejected 0 lost 0, failed 0, unconfirmed 0
zone-3: 3 wanderers, rejected 0 lost 0, failed 0, unconfirmed 0
zone-4: 4 wanderers, rejected 0 lost 0, failed 0, unconfirmed 0
```
With step 7 the counts depend on the crossings; they add up to 13, rejected 0 and lost 0: a zone that stops settles the
moves under way first, so a wanderer that was crossing is in one zone, the one it left or the one it reached. A move
that a stop ended counts as a failed move.

### Save and load a scenario

1. At the bottom of the panel, "Scenario file" says `scenario.json`, in the folder the window was started from. Tick
   "Open the walls", then "Save": the zones stop for an instant, then run again; the banner says
   `Scenario saved: 12 agents in 4 zones, /…/scenario.json.`
2. Move `wanderer-2` and add a wanderer, then "Load…": a dialog asks `Replace the agents of 4 zones?`, says how many
   agents go and come, and that it cannot be undone; the focus is on "Cancel". "Replace": the twelve wanderers of the
   file are back, each at its place with its walls open, the thirteenth is gone, and the banner says
   `Scenario loaded: 12 agents in 4 zones.`
3. End the host, then start it from the file; the window draws what it finds:
   ``` bash
   build/debug/Examples/Wanderers --scenario scenario.json
   ```
   The wanderers are where they were saved. With `Examples/17-wanderers/three-zones.json`, three zones of two wanderers each,
   drawn in a grid of 2 × 2 with one square empty; the walls open onto the zones beside, as drawn.

### Add and stop a zone

1. At the bottom of the panel, above the scenario, "Name of the zone" proposes `zone-5`. "Add a zone": the banner says
   `Created: "zone-5".`, and the map goes from 2 × 2 to 3 × 2, `zone-5` under `zone-2`, beside `zone-4`.
2. With the walls open, a wanderer of `zone-2` that reaches its lower side goes on into `zone-5`.
3. Choose `zone-5`, then "Stop the zone…": a dialog says that it stops with its agents, how many, and that it cannot
   be undone; the focus is on "Cancel". "Stop": `zone-5` leaves the map, and the neighbours are those of four zones
   again. A wanderer on its way into the zone when it stops stays in the zone it left, or comes back to it, unless it
   had already started in `zone-5`: it then stops with the others.
4. "Load…" a file that names `zone-5`: the dialog says it is created first; the loading creates it, then fills it.

## The scenario file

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

- Environments by name, agents by name and type, and what `save_state()` gives for each (`saved_state`, an object,
  missing when the agent saves nothing). Nothing in it belongs to the window: another system is saved the same way.
- Not kept: the ids (an agent loaded gets a new one), the settings of the environments (the host sets them), an agent
  with no type or whose state is not an object (it could not be built again: the banner names it).
- A file of another version, or not a scenario, is refused, with its reason; nothing is sent.
- Written beside, then renamed over the file: a file is never half written.

What "Save" does:
- Where the window may act: it pauses the zones that run (those already paused stay as they are), waits for a reading
  where no agent is on its way and every agent seen is listed in a zone, asks the state of each agent, writes the file,
  then resumes the zones it paused, and those only. It gives up after 30 readings, says why, and resumes them.
- Where it only reads (over a network, by default): it cannot pause, so it reads the states at once, writes each
  agent once, and the banner adds `Read without a pause: an agent going from one zone to another may be missing.`

What "Load…" does, where the window may act (it is grey where it only reads, with the reason):
- the zones of the file are found here by name; a zone of the file missing here is created first, asked of the first
  zone, and the loading waits for a reading that lists it (30 readings at most, else it gives up and says why); then
  the agents of the zones of the file are removed, those of the file added with their states; a zone here missing
  from the file is not touched; a file none of whose zones is here is refused;
- the zones are paused first and resumed after, as for a saving; an addition refused is counted:
  `Scenario loaded in part: 11 of 12 agents added.`, then why.

## Over a network

The host can listen on Zenoh, on 127.0.0.1 and a port, and the window read it from there:
``` bash
build/debug/Examples/Wanderers wanderers zenoh 7447
cargo run --release --manifest-path tools/Cargo.toml -p cam-wanderers -- --url zenoh://127.0.0.1:7447/wanderers
```
Over a network a client only reads unless the environment opens the actions to it
([`docs/ADMIN.md`](../../docs/ADMIN.md)): the dots walk, the buttons are grey, a drop is refused and the banner says
why. A wanderer under the pointer is held, and the box opens the walls, still: those are messages, not actions of the
channel.

## Command lines

- `Wanderers [--turns N] [--scenario <file>] [namespace [zenoh <port>]]`: the namespace `wanderers` on the loopback of the
  machine by default, or the Zenoh peer that listens on 127.0.0.1:<port>; with a scenario file, its environments and
  their wanderers instead of the four zones; `ready` once the environments are connected; until the standard input
  closes, or for N turns. A file that cannot be read, or that is not a scenario of wanderers, is said on the error
  output, with the exit code 2, before any environment opens.
- `cam-wanderers [-n <namespace>] [--url <url>] [--lang fr|en]`: the namespace `wanderers` and English by default; a URL as `cam --url`
  (`zenoh://host:7447/site`, `mqtt://broker/site`, `mqtts://`). `--help` and `--version`; a line badly written says
  what is wrong in both languages, with the exit code 2. On the machine, the rendezvous folder follows
  `CAM_LOCAL_DIR`, as for every tool.

## Accessibility

WCAG 2.2, level AA, as the console:
- every zone and every dot is a control named in the AccessKit tree (`zone-1, 3 agents`, `wanderer-2, zone-1`), reached
  by Tab; Enter or Space chooses it;
- dragging has its single-pointer equivalent: the panel, "Move to", then "Move" (2.5.7);
- a dot is a disk of 16 points and a target of 24 (2.5.8); the agents of the zone chosen are also listed as buttons of
  32 points;
- a wanderer under the pointer stops, drawn and in `Wanderers`, until half a second after the pointer left it, so
  that a hand catches it; one that walks under the pointer goes under it;
- "Open the walls" is a check box with its name; its help ("Walls open: a wanderer that touches an inner side goes on
  into the next zone.") is its description and its tooltip; when the wanderers do not all say the same, it is mixed
  (`Toggled::Mixed`) and a line says how many have them open; its box is square, as a check box, not round as a radio
  button;
- the map moves by itself: "Freeze the display" stops it (2.2.2);
- an agent on its way is a hollow ring, and says so in its name, not by a colour only (1.4.1);
- the outlines and the dots pass 3:1 against what they are drawn on, in both themes (1.4.11);
- the banner is a polite live region (4.1.3); before the first action, its place says "No action yet." in grey, so
  that the map does not move when the first outcome comes;
- the name of a dot is written above it, under it at the top of its zone, and never over the name of the zone nor past
  its sides;
- "Scenario file" is a field with its visible label; an empty field says "Name the file." under it; under the buttons,
  a line says what keeps them grey ("Saving…", "No zone read yet.", or why the window only reads);
- the dialog that confirms a loading opens with the focus on "Cancel", as for a removal;
- the window holds at 960 × 540 points.

## Files

| File | Role |
|---|---|
| `Wanderers.cpp` | The host: the type `Wanderer`, the four zones or those of a scenario file, the neighbours in the grid of the window, the command line, the counters at the end |
| `three-zones.json` | A scenario of three zones of two wanderers each, their walls open |
| `cam-wanderers/Cargo.toml` | The crate, a member of the workspace of `tools/` (its lock, its lints, its build folder); no dependency that the console does not already have |
| `cam-wanderers/src/main.rs` | The command line, then the window (eframe, OpenGL) |
| `cam-wanderers/src/scene.rs` | The model, without a window: the reading of the namespace (the agents with their observables, their walls among them, a reading starting 50 ms after the previous one started or at once when it lasted longer, about sixteen a second against `Wanderers`, each waking the window; the role and the pause of each environment at every reading, its types once a second; when a saving asks them, the states of the agents), the zones in a grid sorted by name, a position turned into a point of its zone and back, the agents without a position in a row at the bottom, a drop turned into a move or the reason it is refused, the landing of a wanderer dropped (its place sent to it once it came, the dot drawn where it was dropped until a reading shows it there), where the name of a dot is written, a free name; the messages of the window (place, hold, walls); whether an agent is alive in a zone |
| `cam-wanderers/src/scenario.rs` | The scenario file, without a window: read, written, its errors said in both languages; the scenario of a reading; the removals and additions of a loading; the saving and the loading as steps that go on reading after reading (pause, wait for a reading where nothing moves, read or replace, resume) |
| `cam-wanderers/src/app.rs` | The window: the header, the map with the wanderer held under the pointer, the panel with the box of the walls, the agent and the zone chosen, the section of the scenario file, the banner, the dialogs that confirm a removal and a loading. The reader thread, the actions and their outcomes, the theme, the icons and the phrases are those of the console |
| `cam-wanderers/tests/scene.rs` | The grid, the positions and back, the agents without one, a drop and its refusals, the landing of a wanderer, the free name, where the name of a dot is written, the window woken by each reading, the walls read and counted, the messages of the window, an agent alive in a zone |
| `cam-wanderers/tests/window.rs` | The window driven without a screen, its accessibility tree read: the names of the zones, the dots and the controls, in both languages; the sizes; a drag and the move it sends; a wanderer drawn where it was dropped and sent its place, in its own zone too, even on a frozen map, not another type, not from the keyboard, not after a move refused; the map that does not move when the banner comes; the dot on top taken; the dot held under the pointer, where the pointer found it, sent a hold at each reading, carried or dropped too, kept from a wanderer walking under it, none sent on its way, for another type or on a frozen map; the box of the walls (ticked, mixed, grey, its description, square), a message to each wanderer alive, the value asked kept until a reading says it; targets of 24 points; the drops refused; the keyboard; the freeze; the add; the removal; the contrast of the marks of the map; the section of the scenario file: a saving that pauses, reads the states, writes the file and resumes, where the window only reads a saving without a pause and "Load…" grey with its reason, a loading confirmed with the focus on "Cancel" that removes then adds, a file that cannot be read said with nothing sent |
| `cam-wanderers/tests/host.rs` | The window against the real host (`CAM_WANDERERS_HOST`, ignored without it): a move from the panel, the agent in its new zone with its id and its place; a drop at a point of another zone or of its own, the wanderer shown there and walking on from there; a wanderer added; a wanderer under the pointer still, then walking on; a single hold that keeps a wanderer still half a second; the walls open, a wanderer crossing an inner side to the right and down, an outer side and a closed wall sending it back; the box lifting the walls of every wanderer; nothing lost; over Zenoh, where the window only reads, the drop on another zone refused and why, the drop in its own zone that sends its point still, the box that lifts the walls still; the host started from a scenario file, its zones and its wanderers in place, a bad file and its reason; with five zones, the walls open onto the zones beside as the window draws them; with the walls open, ten saves in a row, each with every wanderer once, the zones running again after; a loading that puts back the wanderers of the file at their place and leaves paused the zones it did not pause |
| `cam-wanderers/tests/scenario.rs` | The file written and read back, replaced whole, its errors; each agent once from a reading; a loading found by name; a saving that pauses only the zones that run, decided on the reading after the click, waits for an agent between two zones, resumes only them, gives up and says why; where the window only reads; a loading that pauses, replaces, resumes |
| `cam-wanderers/tests/cli.rs` | The command line as a user runs it: a line badly written said in English, or in French with `--lang fr`, with the exit code 2; the help in English unless French is asked |
| `cam-wanderers/tests/fixtures/zones.rs` | Four zones of three wanderers, as one reading |
| `cam-wanderers/tests/fixtures/states.rs` | The states the wanderers of a reading would save |
| `cam-wanderers/examples/captures.rs` | The captures of the window, drawn by wgpu, in light and dark, in French and English, at 1440 × 900 and 960 × 540, the wanderer held and the box of the walls among them; given the host, the window that reads it (the example `wanderers-captures`, named apart from the captures of the console) |

## Tests

``` bash
cargo test --manifest-path tools/Cargo.toml -p cam-wanderers               # the scene and the window, without a screen
ctest --preset debug -R "examples.Wanderers|rust.cam"                # the host for 40 turns; the window against the host
```
`examples.Wanderers` runs the host for 40 turns; `examples.Wanderers.scenario` from `three-zones.json`, and
`examples.Wanderers.bad_scenario` from a file that is not there. The tests against the host run with the label `rust`
([`tests/rust/`](../../tests/rust/README.md)), which builds the host a second time as `cam_wanderers_host`, even without
`-DBUILD_EXAMPLES=ON`. The captures are drawn by hand, the host given to draw it too:
``` bash
cargo run --manifest-path tools/Cargo.toml -p cam-wanderers --example wanderers-captures -- <folder> build/debug/Examples/Wanderers
```

## Not yet

- The positions are read, not pushed: a reading awaits the turns of the environments, so the dots move by one of their
  steps about sixteen times a second; they do not glide from one reading to the next.
- The file is typed in the field, not chosen in a dialog of the system.
- The walls open for every wanderer at once, not for one zone.
