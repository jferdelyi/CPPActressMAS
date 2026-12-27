# 18 · flock: agents in a plane

A sky without cells: a bird stands at any point, and looks at the birds around it, in a circle. At each turn it turns a
little, by three rules:

1. **keep apart**: away from a bird that is too close;
2. **fly the same way**: towards where the others head;
3. **stay together**: towards where the others are.

No rule speaks of a flock, and no bird leads. Flocks appear all the same.

![The window: two flocks that fly the same way, one bird in orange, and in a circle those it sees, in blue](../../docs/images/flock.png)

- **The sky** (`Flock.hpp`) is a `cam::Plane` whose edges are joined: a bird that leaves by one side comes back by the other,
  and the birds see each other across. A look reads the birds nearby, never all of them.
- **What a bird shows** is where it heads, nothing else: its place is known by the sky.
- **Every bird of a turn** sees the sky as it was when the turn began: the same seed gives the same flight, whatever the
  number of threads.
- **The window** (`main.cpp`) follows one bird, in orange.

## Run it

``` bash
cmake --preset debug
cmake --build --preset debug --target Flock
build/debug/Examples/Flock
```

The window needs raylib, as [`13-game-of-life`](../13-game-of-life/README.md).

## What you see

400 birds that head anywhere. Press Play: small groups form, meet and join. The number under the sky says how much they
fly the same way, from 0 % to 100 %. The circle is what the orange bird sees, and the birds inside are blue.

Change the three weights in `Bird::default_action()` to see other flocks, or none.

## What it uses

| Function | Header | Role here |
|---|---|---|
| `Environment::create_space<Sky>(...)` | `CPPActressMAS/Environment.h` | Makes the plane: its sides, how far the birds look, its edges |
| `Plane::add<Bird>(point, ...)` | `CPPActressMAS/Plane.h` | Puts a bird at a point |
| `Situated::look(distance)` | `CPPActressMAS/Plane.h` | The birds in a circle, each with its `m_place` and its `m_view` |
| `Situated::here()`, `move_to(point)`, `show(view)` | `CPPActressMAS/Plane.h` | Where the bird is, where it goes, where it heads |
| `Plane::offset(from, to)`, `distance(from, to)` | `CPPActressMAS/Plane.h` | The shortest way to another bird, across an edge or not |
| `Space::picture()` | `CPPActressMAS/Plane.h` | The whole sky, for the window |

Its test, `examples.Flock` ([`tests/examples/flock.cpp`](../tests/examples/flock.cpp)), runs the birds without the window:
they end up flying the same way, part when they are too close, and see each other across an edge. To place agents in
another kind of space: [docs/SPACES.md](../../docs/SPACES.md).
