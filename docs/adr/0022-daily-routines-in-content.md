# 0022. Daily routines come from content

- Date: 2026-11-30
- Status: approved, implemented, tested, measured. Realm fixture only: no change to the engine or the Lua API.

## Context

The people of the realm only had dawn and dusk. They ate, drank and worked when body or purse asked, so their days had no shape.

## Decision

- The sun is a machine that emits the hours people live by (4h, 6h, 7h, 12h, 13h, 18h, 20h, 22h), a week at a time. On the seventh day 7h and 13h call to the fair.
- Rules send each mark to everyone who may hold an office. Each part of the day is a state; the walk there is a state of one hour.
- Each office has two tasks and a fair deed. Each person has a habit of their own, before dawn or in the evening.
- Places are points along each person's own street, so one `move` of `goal.z` sets where to walk.
- A call interrupts the day; the next mark takes it up again. Meals are not interrupted by thirst.
- Heirs have no routine.

## Alternatives

| Option | Not chosen because |
| --- | --- |
| Keep acting on needs only | It is what was asked to change |
| An hour condition in the engine (`when = { hour = 12 }`) | New public API for what rules and events already express; offered to the user, who chose the marks |
| Priorities picked by the engine, as in Veloren | A new behavior system, far larger than the request |
| Places as two-axis targets | A `move` writes one field, so every walk would take two hours of setting out |

## Measured

216000 ticks (an hour of running, about 24 world years), debug build, this machine:

- 10 deaths and 6 successions, as before the routines.
- 257 lootings, 398 repelled raids, 655 troop departures, close to before; the history test passes unchanged.
- No warnings; about 9.1 million log lines in about 50 s.

## Limits

- Work in the routine earns nothing: the purse still fills only in `working`, when it runs low.
- A woken or just cured person rests until the next mark.
- Places are small offsets, so in `--window` cubes of different generations can overlap. The window was not looked at.
- The week is not in the calendar: only the sun counts it.

## Revisit when

- a second game needs routines, which would argue for an hour condition or schedules in the engine;
- work has to produce goods or money;
- places have to be shared by many people, or two-axis paths matter.

## Sources

Read on 2026-11-30, as summaries by a fetch agent.

- [Minecraft Wiki, Villager](https://minecraft.wiki/w/Villager): schedules by time of day, depending on age and job, interrupted by more urgent goals.
- [Veloren, rtsim npc_ai](https://gitlab.com/veloren/veloren/-/raw/master/rtsim/src/rule/npc_ai/mod.rs): activities chosen by priority from day period and weekend, interrupted by events.
