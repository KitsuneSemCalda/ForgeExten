# 0015. Text fields

- Date: 2026-11-29
- Status: approved, implemented and tested.
- Extends ADR 0004: a component field is a number, a boolean or a text.

## Decision

- A string default in `register.component` makes a text field. Entity types and overrides set their own value.
- Boot keeps each text once in `Content::texts`; the field stores its index. `ecs::World` and the tick do not change.
- A text is only shown: behaviors and `when` require number fields and reject it. `--debug` logs it.
- At most 64 bytes, without control characters, so that a script cannot forge log lines.

[The realm fixture](../../tests/fixtures/realm/packages/base/npcs.lua) is the working example.

## Alternatives

| Option | Not chosen because |
| --- | --- |
| The name inside the entity name | No sheet to query, and only `a-z`, `0-9` and `_` |
| Numbers indexing a list in Lua | The list is gone after boot, so the log shows numbers |
| A string column in the ECS | A second kind of storage, with allocation on spawn, for values that never change |

## Limits

- A text cannot change during the game.
- The index is held in a float, exact up to about 16 million texts.
- A debug line with long texts can make spdlog allocate.

Not measured: boot time and memory. The tick has no new code.

## Revisit when

- a text has to change during the game, or a behavior has to read one;
- something other than the log shows texts (it will need fonts);
- boot spends noticeable time interning.

## Sources

Read on 2026-11-29. Both treat a name as data apart from logic; neither page describes its storage.

- [Bevy `Name`](https://docs.rs/bevy/latest/bevy/ecs/name/struct.Name.html)
- [Flecs entities and components](https://www.flecs.dev/flecs/EntitiesComponents.html) (read in part)
