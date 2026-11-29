# 0003. Lua format of `register.entity` for phase 1A

- Date: 2026-11-29
- Status: superseded by [ADR 0004](0004-lua-described-content.md). Kept as a record.

## Decision

```lua
register.entity("base:door", {
    components = {
        rotation = { angle = 0 },
        swing = { closed_angle = 0, open_angle = 90, speed = 180 }, -- degrees, degrees per second
    },
})
```

- The name is `namespace:name`, so that two mods cannot collide by accident.
- `components` is a map from component name to a table of fields. C++ owns the set of components and their fields. Missing fields take the C++ default.
- `swing` requires `rotation`. `lock = {}` has no fields.
- Fields are read without metamethods. Scripts get the `base`, `math`, `string` and `table` libraries; they are not sandboxed.
- Boot fails with an error on: unknown component, unknown field, wrong type, non-finite number, `speed` not greater than zero, malformed name, or a name registered twice.
- The loader processes components in the order of the C++ schema, never in `pairs` order.
- Definitions are copied into C++ structs at boot. No Lua value is read after boot.
- No `format_version` yet: package formats are not defined.

## Alternatives

| Option | For | Against |
| --- | --- | --- |
| `components` as an array of `{ type = ... }` | Keeps declaration order | Allows the same component twice |
| Chained builder, `register.entity(n):with(...)` | Errors point at the exact call | Needs usertypes; less like data |
| `data:extend({{ type, name, ... }})`, as in Factorio | One entry point for every kind of content | Generic before there is a second kind |
| JSON, as in Minecraft Bedrock | No code to run | Lua is already the scripting layer |

## Observed

sol2 3.5.0 with Lua 5.4, on one machine:

- `get_or` returns the default both for a missing key and for a value of the wrong type. A typo or a bad value would be silently ignored, hence the explicit validation.
- `pairs` order over the same table changed between runs.
- A key written twice in a table constructor keeps the last value, with no error. The engine cannot detect this.

In the tests, error messages carry the Lua traceback with the line, and errors raised from C++ pass under AddressSanitizer and UndefinedBehaviorSanitizer.

## Revisit when

- mods need to extend or override another mod's definition;
- a second kind of content has to be registered;
- components need nested or list values;
- package formats are defined.

## Sources

Read on 2026-11-29.

- [Bedrock entity behavior](https://learn.microsoft.com/en-us/minecraft/creator/documents/entitybehaviorintroduction)
- [Factorio `data:extend`](https://lua-api.factorio.com/latest/types/DataExtendMethod.html)
- [sol2 table API](https://sol2.readthedocs.io/en/latest/api/table.html) (documents 3.2.3)
- [sol2 safety options](https://sol2.readthedocs.io/en/latest/safety.html)
