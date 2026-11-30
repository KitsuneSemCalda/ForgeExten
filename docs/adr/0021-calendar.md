# 0021. A calendar declared by content

- Date: 2026-11-30
- Status: approved, implemented, tested.
- Amends ADR 0018.

## Context

The log told time in minutes of running, while the story of a game happens in days.

## Decision

- `register.calendar(name, { ticks_per_day, days_per_year, text })`, at most one per game. Log lines read `tick N (date): text`, the date written by `text` with `{year}`, `{day}` and `{hour}`.
- The calendar only tells time. The engine still steps at 60 a second and `move` speeds stay per real second; content converts.
- Without a calendar the log keeps `MM:SS`.
- The realm makes a tick an hour: dawn, dusk and sleep, a meal and a drink a day, a year of age each 365 days.

## Alternatives

| Option | Not chosen because |
| --- | --- |
| A fixed scale in the engine | Every game would measure in the same days |
| Changing only the realm's label | Marches of seconds would read as days while thirst came monthly |
| Speeds per tick or per world day | Changes the behavior API and all content |
| Slowing the engine so a day takes long | A year would not pass within a session |

## Limits

- Years have no months or seasons, and the date starts at year 1.
- The calendar cannot be overridden by a mod.
- No built-in day and night: content makes them.

## Revisit when

- a game needs months or seasons;
- content wants to write speeds in world time;
- behaviors need to read the date.

## Sources

Read on 2026-11-30.

- [Dwarf Fortress wiki, Time](https://dwarffortresswiki.org/index.php/Time): world time counted in ticks (1200 a day in fortress mode)
