# 0030. Round bodies, contacts that carry ids, and solid pushing

- Date: 2026-12-01
- Status: approved (the user chose bodies with a contact event that carries the id), implemented, tested (also with ASan and UBSan) and measured.
- Uses [ADR 0028](0028-generation-in-ids.md) (ids with a generation) and ADR 0029's controlled entity. Extends [ADR 0013](0013-models.md) (`engine:position`).

## Context

An action game needs to know who touches whom, and solid things must not walk through each other. Until now the world had positions that only the content moved, and no way to ask what was near. The spike (ADR 0027) measured a hand-written grid at 66 to 90 ns for each entity.

## Decision

- `engine:body { radius = 0.5, solid = 0, fixed = 0 }`, a circle on the ground (x and z of `engine:position`, y is ignored). An entity type with a body must have a position (boot error).
- `register.contact(name, { a, b, event })`: when a body of type `a` and one of type `b` overlap (distance below the sum of the radii), each gets `event` carrying the other's id and generation. Content keeps them with `store` and `store2` (ADR 0028) and hits with `to = "carried"`. At least one of the two types must hear the event.
- After the systems have run, the engine finds the pairs with a hash grid in C++: the cell is twice the widest radius, cells are hashed into a table of the world's capacity doubled (a power of two), and the 9 neighboring cells are read once each. Solid bodies that overlap are pushed half each, or all on the one that is not fixed, in one pass. Then the events are delivered and the rules answer in the same tick.
- Fixed limits for each tick, per entity of the world's capacity: 8 touches and 64 pair checks. A crowd past them loses the last touches and logs one short warning (ADR 0011's rule for loops).
- Storage is reserved when the world's capacity is reserved and grows with it. The loop does not allocate.

## Alternatives

| Option | Not chosen because |
| --- | --- |
| Pushing only, no events (the user's other option) | The content could not know who touched whom, which combat needs |
| A grid sized from the world's extent | Needs the extent each tick and a table that grows; a hash into a fixed table does not allocate |
| Contacts told once, on entering | Needs the previous tick's pairs kept and sorted; level events are enough while a state leaves the one that hears them |
| Boxes or 3D bodies | Not needed for an action game on a plane; the hash grid would need a third axis |

## Limits

- A contact is told on every tick of an overlap, not once.
- One push for each pair per tick: a pile of solid bodies opens up over a few ticks, and a fast body can pass through a thin wall in one tick (no sweeping).
- A body with an unusable radius or position is left out silently.
- The y axis is ignored; no stairs, no jumping over things.
- `fixed` only means something with `solid`.

## Measured (i5-1135G7, release, one thread, `run --ticks 301`, boot subtracted)

Mobs walking back and forth with a machine, bodies of radius 1 in a square with about 0.05 bodies for each square meter, told to touch:

| Bodies | Without bodies, ns per entity per tick | With bodies and contacts | Added |
| --- | ---: | ---: | ---: |
| 10 000 | 23 | 158 | 135 |
| 50 000 | 25 | 179 | 154 |
| 110 000 | 24 | 233 | 209 |

That is 25.7 ms a tick at 110 000 bodies, within 50 ms (20 Hz) but with no room left for the interest pass of the server. It is 2 to 2.3 times the 66 to 90 ns of the spike's hand-written grid. The cause was not profiled; the likely ones are a field lookup for each read (ADR 0004's finding) and the table of the capacity doubled, which is cleared each tick. Not covered: dense crowds (the tests cover correctness and the limits), other compilers, memory.

## Tested

`tests/runtime/test_bodies.cpp`: an overlap tells both with the right id and generation; far and exactly touching bodies are not told; a contact is enough to hit the one touched; solid bodies end up the sum of the radii apart, a fixed wall does not move and others pass through; bodies at the same place are pushed apart; bad radii and positions are left alone; the pairs found equal a brute-force count for 150, 1000 and a dense 600 bodies with the world growing from capacity 4 (the dense one is bounded by the limits); the boot errors. `tests/runtime/test_game.cpp`: no allocation over 200 ticks of contacts and pushing.

## Revisit when

- the 25 ns to 233 ns grows into the budget: profile and cache the field slots before touching the design;
- a game needs contacts told once, thin walls, or a third axis;
- two bodies of one type must not be pushed by each other (layers).
