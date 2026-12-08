# Example: the toy

A live demo of the tools, without a C# original: wandering agents in four environments, drawn in a window and moved
from one environment to another by drag and drop. The window runs no agent: the behaviour of an agent is C++ code, so
the agents live in a host program, and the window is a client of the namespace, as the console is. It reads and acts
through the administration channel ([`docs/ADMIN.md`](../../docs/ADMIN.md)).

| Part | What it is |
|---|---|
| `Wanderers.cpp` | `Wanderers`, the host, in C++: four environments of one program, `zone-1` to `zone-4`, three wanderers each. A wanderer walks in its square (x and y from 0 to 1), a step per turn, turning a little at random and bouncing on the sides. It publishes its position as the observables `x` and `y`; its state (x, y, heading) travels with it, so a wanderer moved goes on from the same place in its new environment, unless it is sent another place (`{"place": {"x": 0.8, "y": 0.25}}`, what the window sends where it was dropped). `Wanderer` is a registered type: a tool adds more |
| [`cam-toy/`](cam-toy) | `cam-toy`, the window, in Rust, a member of the Cargo workspace of [`tools/`](../../tools/README.md): the environments as zones in a grid, each agent as a dot at its position; a dot dragged to another zone moves the agent there; a wanderer lands at the point where it was dropped, in another zone or in its own |

```text
Wanderers (C++): zone-1 to zone-4, three wanderers each
   a step per turn, 50 ms between two turns; x and y published as observables
        |  the administration channel, on the loopback of the machine
cam-toy (Rust): reads the agents and their observables about sixteen times a second, draws each reading as it comes
   a drop on another zone is the action move, then the point of the drop sent to the wanderer; in its own zone, the
   point only; "Add a wanderer" is the action add
```

## Build

From the root of the repository:
``` bash
cmake -S . -B build/debug -DBUILD_EXAMPLES=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build build/debug --target Wanderers                         # build/debug/Examples/Wanderers
cargo build --release --manifest-path tools/Cargo.toml -p cam-toy     # tools/target/release/cam-toy; Rust 1.100 or later
```

## Try it

Two terminals, from the root of the repository. The host first; it says `ready`, then runs until its standard input
closes:
``` bash
build/debug/Examples/Wanderers
```
Then the window, on the namespace `toy` of the host (French by default, English here):
``` bash
cargo run --release --manifest-path tools/Cargo.toml -p cam-toy -- --lang en
```

1. Four squares, `zone-1` to `zone-4`, and twelve dots that walk.
2. Catch `wanderer-2` in `zone-1` (a dot under the pointer waits there, the agent walks on) and carry it over
   `zone-4`: the zones that take its type are outlined and say "Drop here". Drop it: the banner says `On its way: wanderer-2 from "zone-1" to "zone-4".`, and the dot stays where
   it was dropped, in `zone-4`, then walks on from there. Dropped in its own zone, a wanderer jumps to that point and
   walks on from there too.
3. Without a mouse: Tab to the dot `wanderer-2, zone-1` (every zone and every dot is a control, named by what it holds),
   Enter chooses it; in the panel on the right, "Move to" `zone-4`, then "Move". The same move, without a point: the
   wanderer goes on from its own place in its new square.
4. Choose `zone-2`, then "Add a wanderer": a new dot, `wanderer-13` unless another name is typed.
5. "Remove…" on the agent chosen removes it, once confirmed. "Freeze the display" stops the map; the system runs on.

A drop that cannot be done sends nothing, and the banner says why: a zone whose program did not register the type of
the agent is not outlined and refuses it; an agent already on its way is refused; a window that may only read moves
no agent. In its own zone, an agent of another type stays where it is, and a wanderer is sent its point even by a
window that may only read: that is a message, not an action of the channel.

To end the host, close its input: Ctrl-D (under Windows, Ctrl-Z then Enter). It stops its four environments and prints
the wanderers of each zone and the messages its transport refused or lost; after the steps above:
```text
zone-1: 2 wanderers, rejected 0 lost 0
zone-2: 4 wanderers, rejected 0 lost 0
zone-3: 3 wanderers, rejected 0 lost 0
zone-4: 4 wanderers, rejected 0 lost 0
```

## Over a network

The host can listen on Zenoh, on 127.0.0.1 and a port, and the window read it from there:
``` bash
build/debug/Examples/Wanderers toy zenoh 7447
cargo run --release --manifest-path tools/Cargo.toml -p cam-toy -- --lang en --url zenoh://127.0.0.1:7447/toy
```
Over a network a client only reads unless the environment opens the actions to it
([`docs/ADMIN.md`](../../docs/ADMIN.md)): the dots walk, the buttons are grey, a drop is refused and the banner says
why.

## Command lines

- `Wanderers [--turns N] [namespace [zenoh <port>]]`: the namespace `toy` on the loopback of the machine by default, or
  the Zenoh peer that listens on 127.0.0.1:<port>; `ready` once the four environments are connected; until the standard
  input closes, or for N turns.
- `cam-toy [-n <namespace>] [--url <url>] [--lang fr|en]`: the namespace `toy` by default; a URL as `cam --url`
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
- a dot under the pointer stays where it is until the pointer leaves it, so that a hand catches it;
- the map moves by itself: "Freeze the display" stops it (2.2.2);
- an agent on its way is a hollow ring, and says so in its name, not by a colour only (1.4.1);
- the outlines and the dots pass 3:1 against what they are drawn on, in both themes (1.4.11);
- the banner is a polite live region (4.1.3); before the first action, its place says "No action yet." in grey, so
  that the map does not move when the first outcome comes;
- the name of a dot is written above it, under it at the top of its zone, and never over the name of the zone nor past
  its sides;
- the window holds at 960 × 540 points.

## Files

| File | Role |
|---|---|
| `Wanderers.cpp` | The host: the type `Wanderer`, the four zones, the command line, the counters at the end |
| `cam-toy/Cargo.toml` | The crate, a member of the workspace of `tools/` (its lock, its lints, its build folder); no dependency that the console does not already have |
| `cam-toy/src/main.rs` | The command line, then the window (eframe, OpenGL) |
| `cam-toy/src/scene.rs` | The model, without a window: the reading of the namespace (the agents with their observables, a reading starting 50 ms after the previous one started or at once when it lasted longer, about sixteen a second against `Wanderers`, each waking the window; the role, the pause and the types of each environment once a second), the zones in a grid sorted by name, a position turned into a point of its zone and back, the agents without a position in a row at the bottom, a drop turned into a move or the reason it is refused, the landing of a wanderer dropped (its place sent to it once it came, the dot drawn where it was dropped until a reading shows it there), where the name of a dot is written, a free name |
| `cam-toy/src/app.rs` | The window: the header, the map, the panel of the agent and of the zone chosen, the banner, the dialog that confirms a removal. The reader thread, the actions and their outcomes, the theme, the icons and the phrases are those of the console |
| `cam-toy/tests/scene.rs` | The grid, the positions and back, the agents without one, a drop and its refusals, the landing of a wanderer, the free name, where the name of a dot is written, the window woken by each reading |
| `cam-toy/tests/window.rs` | The window driven without a screen, its accessibility tree read: the names of the zones, the dots and the controls, in both languages; the sizes; a drag and the move it sends; a wanderer drawn where it was dropped and sent its place, in its own zone too, even on a frozen map, not another type, not from the keyboard, not after a move refused; the map that does not move when the banner comes; the dot on top taken; the dot held under the pointer; targets of 24 points; the drops refused; the keyboard; the freeze; the add; the removal; the contrast of the marks of the map |
| `cam-toy/tests/host.rs` | The window against the real host (`CAM_TOY_HOST`, ignored without it): a move from the panel, the agent in its new zone with its id and its place; a drop at a point of another zone or of its own, the wanderer shown there and walking on from there; a wanderer added; nothing lost; over Zenoh, where the window only reads, the drop on another zone refused and why, the drop in its own zone that sends its point still |
| `cam-toy/tests/fixtures/zones.rs` | Four zones of three wanderers, as one reading |
| `cam-toy/examples/captures.rs` | The captures of the window, drawn by wgpu, in light and dark, in French and English, at 1440 × 900 and 960 × 540; given the host, the window that reads it |

## Tests

``` bash
cargo test --manifest-path tools/Cargo.toml -p cam-toy               # the scene and the window, without a screen
ctest --preset debug -R "examples.Wanderers|rust.cam"                # the host for 40 turns; the window against the host
```
`examples.Wanderers` runs the host for 40 turns. The tests against the host run with the label `rust`
([`tests/rust/`](../../tests/rust/README.md)), which builds the host a second time as `cam_toy_host`, even without
`-DBUILD_EXAMPLES=ON`. The captures are drawn by hand, the host given to draw it too:
``` bash
cargo run --manifest-path tools/Cargo.toml -p cam-toy --example captures -- <folder> build/debug/Examples/Wanderers
```

## Not yet

- The positions are read, not pushed: a reading awaits the turns of the environments, so the dots move by one of their
  steps about sixteen times a second; they do not glide from one reading to the next.
- No scenario saved and loaded again, no environment created from the window.
