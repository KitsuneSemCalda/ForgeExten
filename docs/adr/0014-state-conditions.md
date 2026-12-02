# 0014. State conditions

- Date: 2026-11-29
- Status: approved, implemented, tested and measured.
- Extends ADR 0010. Amended by [ADR 0019](0019-same-tick-answers.md): conditions are also checked on entry, and the one-transition limit below is gone. Behaviors can now add and subtract ([ADR 0026](0026-set-and-add.md)), which lifts the last limit below.

## Decision

A state may list `when = { { value, at_least | at_most, to }, ... }`, so that field values choose the next state.

- `value` and the bound are number fields, written `alias.field` as in behaviors.
- Both comparisons include the bound: `move` stops exactly on its target.
- Checked in C++ every tick while in the state, before `run`, in the order written. The first that holds is taken and `run` does not happen on that tick.
- One transition per entity per tick, so states whose conditions lead to each other cost one step each tick.
- A `destroy` state has no `when`.

[The realm fixture](../../tests/fixtures/realm/packages/base/npcs.lua) is the working example.

## Alternatives

| Option | Not chosen because |
| --- | --- |
| Lua only | `move` is the only behavior, so no value could choose between two states |
| Utility scoring | Larger API and implementation; not prototyped. Order of conditions is enough for the needs at hand |
| Strict `above` and `below` | A bound equal to where `move` stops would never hold |

## Limits

- One comparison per entry. "And" takes an intermediate state, one tick later.
- Compares two fields; a constant needs a field of its own.
- Reads only the entity's own components.
- Behaviors still cannot add or subtract, so a purchase cannot take a price from a purse; content moves the value toward zero for a while.

## Measured

i5-1135G7, GCC 16.2.1, xmake release, single thread, best of five. One machine, one state that runs a `move`, with false conditions. µs per tick:

| Entities | Before | No condition | 1 | 4 | 8 |
| --- | --- | --- | --- | --- | --- |
| 15 | 0.30 | 0.29 | 0.38 | 0.68 | 1.04 |
| 10 000 | 187 | 185 | 241 | 432 | 682 |
| 100 000 | 1893 | 1828 | 2437 | 4372 | 6798 |

About 6 ns per false condition per entity.

Not covered: conditions that hold often, several machines, parsing, memory use.

## Revisit when

- content repeats intermediate states to express "and";
- choosing by the first condition that holds is not enough and options have to be weighed;
- a game has to compare with another entity or add to a value;
- profiling shows condition checks as a bottleneck.

## Sources

Read on 2026-11-29. All three evaluate conditions natively and define which transition wins.

- [SCXML](https://www.w3.org/TR/scxml/): eventless transitions with `cond`, first in document order (read in part)
- [Unity Animator transitions](https://docs.unity.com/en-us/engine/current/manual/animation-section/animation-mecanim/animation-animator-controller/animation-state-machines/class-transition): conditions with greater and less
- [Unreal StateTree](https://dev.epicgames.com/documentation/en-us/unreal-engine/overview-of-state-tree-in-unreal-engine): conditions tested on tick
