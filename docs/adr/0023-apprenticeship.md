# 0023. Heirs learn their craft step by step

- Date: 2026-11-30
- Status: approved, implemented, tested, measured. Realm fixture only: no change to the engine or the Lua API.
- Extends ADR 0022.

## Context

An heir said "learns the family's craft" until taking a post, whatever their age or the years gone by.

## Decision

- A `base:craft` component holds what someone knows, from 0 to 1. Lessons from the age of seven and work at a post add to it with `move`.
- Below seven an heir watches; then helps, practises from a third, works almost alone from two thirds and masters it at 1. Mastery is told once.
- Heirs have a day: lessons in the morning where the family works, play or chores after noon, meals, the fair and sleep.
- Whoever takes a post before mastering it gets half the wage and 3 less attack and guard, and keeps learning at work until both are restored.
- Heirs start knowing `(age - 7) / 18` of it.
- What a child remembers (hunger, surplus, a sacking) still chooses the office. Each memory has its own copy of the day's states, and the sacking now fades through a system, so that lessons can use the state's behavior.

## Alternatives

| Option | Not chosen because |
| --- | --- |
| Stages by age alone | Everyone would learn the same; offered to the user |
| Practice alone | A child of two could master a craft; offered to the user |
| Leave the post empty until mastery | Villages could empty and the history stall; offered to the user |
| A second entity for memory or for learning | The choice of office would need events between two entities |

## Measured

216000 ticks (about 24 world years), debug build, this machine:

- Heirs master their craft between year 1 (the eldest) and year 16 (the youngest).
- No one took a post as a novice: the first death comes in year 11. Lootings, repelled raids, departures, deaths and successions are the same as without apprenticeship.

## Limits

- The novice penalty is covered by tests but does not show in this history.
- What is learnt counts for any office the heir takes, not only the family's.
- Heirs watch from home no one in particular: no teacher is named.
- Heirs do not drink while heirs, as before.

## Revisit when

- the history should feel the novices: earlier deaths, slower learning or heirs born during the game;
- crafts should be separate, so that taking another office starts over;
- behaviors can add or compare numbers, which would replace the fixed penalty.

## Sources

Same as ADR 0022.
