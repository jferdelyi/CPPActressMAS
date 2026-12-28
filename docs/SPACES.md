# Spaces

A space is where agents stand, for those that need a place. Two come with CPPActressMAS: a grid of cells and a plane.
This page says how to use them, and how to write one of yours.

An agent needs no space: it sends, shows, looks and shares without one. Any agent may read one.

## Use one

| | [`Grid`](../include/CPPActressMAS/Grid.h) | [`Plane`](../include/CPPActressMAS/Plane.h) |
|---|---|---|
| a place | `Cell{column, row}` | `Point{x, y}`, any number |
| agents at a place | one, or many where the program allows it | any number |
| `look(distance)` | a square: 1 for the eight cells around | a circle |
| the edges | nobody goes beyond | walls, or joined: out by one side, back by the other |
| start with | [13-game-of-life](../Examples/13-game-of-life/README.md) | [18-flock](../Examples/18-flock/README.md) |

``` cpp
using Sky = cam::Plane<View>;                                  // what a bird shows
class Bird : public cam::Situated<Sky> {
public:
	using Situated::Situated;                                  // built from its name

	void default_action() override {
		for (const auto& [point, view, id]: look(5.0)) { /* ... */ }
		move_to({here().m_x + 0.3, here().m_y});
	}
};
auto& sky = environment.create_space<Sky>(100.0, 60.0, 5.0, cam::Edges::Joined);  // 5: how far they usually look
sky.add<Bird>({12.5, 40.0}, "swift");
```

The third number is the size of the boxes where the plane keeps its agents. Any `look` gives the right agents; that of
this distance is the fastest.

**A ground**, what a place is made of whoever stands there: grass, a wall, water. A grid takes one as its second type. A plane has
none; if you want one, build the same space with a ground for each box of its map:

``` cpp
using Field = cam::Grid<View, Ground>;                         // a ground for each cell
using Moor = cam::Space<View, cam::PlaneMap, Ground>;          // a ground for each box, 5 by 5 here
auto& field = environment.create_space<Field>(40, 30);
auto& moor = environment.create_space<Moor>(cam::PlaneMap(100.0, 60.0, 5.0, cam::Edges::Walls));
field.change_ground({2, 5}, [](Ground& ground) { ground = Ground{}; });
```

An agent of `Moor` is a `cam::Situated<Moor>`: the plane and the grid are this same `cam::Space`, with a map each.

## Write yours

You write the geometry, in a class that knows nothing of the agents: a map. CPPActressMAS does the rest: births, moves,
deaths, the three modes, the threads, the pictures for a window, the migration, the tools.

A map cuts the space in boxes, numbered from 0. The agents are kept there, so that a look reads a few boxes and never
all the agents.

| A map has | It says |
|---|---|
| `Place` | where an agent stands: a small type, with `==` |
| `Distance` | how far an agent looks |
| `ONE_EACH` | `true`: a box holds one agent, and a move to a taken box is refused; `false`: any number |
| `boxes()` | how many boxes there are |
| `box(place)` | the box of a place |
| `accept(place)` | the place as it is kept, or nothing if it is outside |
| `around(place, distance)` | the boxes to read to see that far, each one once: a `std::vector`, or a `cam::Block` for a rectangle |
| `reaches(from, to, distance)` | whether one sees the other |

Then `using Board = cam::Space<View, HexMap>;` is a space, made by `create_space<Board>(HexMap(6, 4))`, and
`cam::Situated<Board>` an agent of it. [HexMap.hpp](../Examples/usages/HexMap.hpp) is a whole one, a board of hexagons;
[space.cpp](../Examples/usages/space.cpp) plays on it.

- **The compiler checks the map** and names what is missing (`cam::ConceptMap`, [Map.h](../include/CPPActressMAS/Map.h)).
- **A debug build stops** on the number of a box that does not exist.
- **`around` may give too many boxes**, never too few: `reaches` has the last word.
- **The other functions only get places that `accept` gave.** That is where a joined edge brings a point back.
- **The size of a box** is yours to choose: about what an agent sees. Too small, a look reads many; too large, it reads
  agents that are too far.
- **A `to_json` for `Place`** lets the tools show where each agent stands. An object gives its fields; any other value is
  under `place`.
- **A `row()`**, if the boxes lie in rows, tells how many there are in one: a turn then reads the memory ahead.
- **A map never changes** once the space is made, and several threads read it at once.
- **Functions of your own**, as `Grid::beside` or `Plane::distance`: put them in the map (`space().map()`), or derive a
  class from `cam::Space` as [Grid.h](../include/CPPActressMAS/Grid.h) does.

To test it, add its kind to [`tests/unit/space_kinds.hpp`](../tests/unit/space_kinds.hpp): the same tests then run on it as
on the grid, the plane and the hexagons, against a model that reads the list of all the agents.

## What every space promises

- In the sequential modes, what an agent does is seen at once.
- In `Parallel`, every agent of a turn sees the space of its beginning. With `ONE_EACH`, a box is taken at once, by one
  agent only, and the box left is free from the next turn.
- A look goes box after box, in the order of `around`, and in a box from the last agent added to the first: the same
  whatever the number of threads. Agents born in a same parallel turn have no order between them.
