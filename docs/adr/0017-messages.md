# 0017. Messages for events

- Date: 2026-11-29
- Status: approved, implemented and tested.

## Decision

- `register.message(event, text)` gives the line the log shows when an entity emits `event`. `{field}` is replaced by that field of the emitter: a text as written, a number without decimals, a boolean as `true` or `false`.
- Each entity type that emits the event must have exactly one component with each field; the boot fails otherwise.
- `register.override.message` lets a dependent package rewrite or translate a line. An empty text hides the event.
- When a game registers any message, events without one, spawns and removals are logged only with `--debug`.
- Fields are read when the event is emitted, so a message works for an entity that leaves the world on that tick.
- Messages are content: they may be in any language. Identifiers and engine errors stay in English.
- At most 160 bytes and 8 fields, without control characters.

## Alternatives

| Option | Not chosen because |
| --- | --- |
| A `say` key in the state | Mixes text with logic, and a mod would have to replace the machine to translate |
| Readable event names | Cannot carry names or values |

## Limits

- Only emitted events have messages; events sent by scenes keep their names.
- A long line can make the logger allocate.
- No plural or gender rules: content generates one line per case.

## Revisit when

- something other than the log shows messages;
- a translation needs plural or gender rules (Fluent handles them).

## Sources

Read on 2026-11-29.

- [Fluent: variables](https://projectfluent.org/fluent/guide/variables.html): named placeholders in translatable messages
