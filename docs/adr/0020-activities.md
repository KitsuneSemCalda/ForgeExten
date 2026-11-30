# 0020. Activities: every tick is told

- Date: 2026-11-30
- Status: approved, implemented, tested and measured.
- Extends ADR 0017.

## Context

Only events had lines, so the log jumped from one to the next and said nothing about what went on between them.

## Decision

- `register.activity(machine, state, text)` is a sentence about an entity in that state. `run` writes one line per such entity on every tick, `tick N (MM:SS): text`, after the lines of the events. An entity whose event had a line that tick is left out: the first version told it twice.
- Values are read at the end of the tick. `{field%}` shows a number field times 100, in activities and messages.
- A game with activities always writes them; there is no option.
- `register.override.activity` lets a dependent package rewrite one.

## Alternatives

| Option | Not chosen because |
| --- | --- |
| A `doing` key in the state | Mixes text with logic, as in ADR 0017 |
| An empty line on quiet ticks | Counts the ticks without saying anything |
| State names on every change | Internal names, and still silent while nothing changes |
| One line per tick | Too long to read, and spdlog allocates for long lines |
| Behind a command line option | The user chose to have it whenever there are sentences |

## Limits

- A tick is silent if no entity is in a state with a sentence.
- Volume grows with entities times ticks.
- A percentage is of the field, not of the way left from where a `move` began.

## Measured

i5-1135G7, GCC 16.2.1, xmake release. The realm writes 40 to 44 lines a tick: 8.2 million lines and 538 MB (before event lines replaced activity lines) for 216 000 ticks, in 10.0 s through a pipe, against about 1.1 s without activities.

Not covered: a terminal as the output, memory use, larger worlds.

## Revisit when

- the output is too large to read or keep, which asks for an option or a filter by entity;
- something other than the log shows what goes on.

## Sources

None outside the project: the choice is about this log's content.
