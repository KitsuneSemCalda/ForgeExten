# 0018. World time in message lines

- Date: 2026-11-30
- Status: approved, implemented and tested. Amended by [ADR 0021](0021-calendar.md): a game with a calendar shows its date instead.

## Decision

A message line reads `tick N (MM:SS): text`. The time is `N / 60` whole seconds, from the tick the line belongs to, and minutes are not folded into hours. Other lines keep `tick N:`.

## Alternatives

| Option | Not chosen because |
| --- | --- |
| Keep only the tick | A reader cannot tell when something happened |
| Only the time | Loses the tick, which `--ticks` and scene events are written in |
| spdlog time flags | They format the wall clock of the line (`msg.time`), so a run with `--ticks` would show no world time |

## Limits

- Lines of ticks within the same second show the same time.
- Only the message lines have it.

## Revisit when

- the step stops being fixed at 60 a second;
- the world gets a calendar of its own, which would be content.

## Sources

Read on 2026-11-30.

- The installed `spdlog/pattern_formatter-inl.h` ([upstream](https://github.com/gabime/spdlog/blob/v1.x/include/spdlog/pattern_formatter-inl.h)): its time flags read `msg.time`.
