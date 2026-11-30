# 0016. Events carry a number

- Date: 2026-11-29
- Status: approved, implemented, tested and measured.
- Extends ADR 0010.

## Decision

- `emit = { name = event, carry = "alias.field" }` sends the field's value, read when the state is entered.
- `on = { [event] = { to = state, store = "alias.field" } }` writes it before entering `to`.
- A `send` rule passes the value on. `spawn` and `scene` ignore it, and events from scenes carry none; then the field keeps what it had.
- Rules see each event once per tick: of the values emitted in a tick, the largest is kept, whatever the order of the entities.
- The string forms of `emit` and `on` are unchanged.

With `when`, one side's value decides what happens to another. [The realm fixture](../../tests/fixtures/realm/packages/base/init.lua) uses it for combat: a soldier's attack reaches the walls and then the people.

## Alternatives

| Option | Not chosen because |
| --- | --- |
| Deciding every pair at boot in Lua | Grows with every combatant, and nothing that changes during the game counts |
| Links between instances and reading their fields | Content cannot address instances (ADR 0010) |
| Delivering every value instead of the largest | Changes the once-per-tick delivery that bounds the work |

## Limits

- One number per event.
- The largest value wins: two attackers do not add up.
- No arithmetic. Derived values (attack from strength and dexterity) are computed at boot, so they do not follow later changes.
- No randomness: the same matchup always ends the same way.

## Measured

i5-1135G7, GCC 16.2.1, xmake release, single thread, best of five. The benchmark of ADR 0014 gave the same figures at 100 000 entities (1843, 2442, 4341, 6795 µs for 0, 1, 4, 8 conditions). The realm runs 216 000 ticks in about 1.2 s and boots in 29 ms.

Not covered: many values carried in one tick, memory use.

## Revisit when

- a game needs values to add up, or more than one value per event;
- a result has to vary between identical matchups;
- the per-tick clearing of one slot per event shows in a profile.

## Sources

Read on 2026-11-29.

- [SCXML](https://www.w3.org/TR/scxml/): events carry data that the receiver reads (read in part)
