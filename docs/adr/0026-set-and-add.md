# 0026. Behaviors that set and add

- Date: 2026-12-01
- Status: approved, implemented, tested and measured.
- Extends ADR 0004 and ADR 0010 (behaviors). Lifts a limit of [ADR 0014](0014-state-conditions.md): behaviors can now add and subtract.

## Context

`move` was the only behavior. Content that needed an assignment or a sum imitated them: a clock wound back with a speed of 1000000, a purchase as a `move` toward zero, a constant kept in a field of its own. The revisit conditions of ADR 0004 and ADR 0014 (a rule that behaviors express poorly; adding to a value) held for the realm fixture.

## Decision

- `behavior.set { value, to }` copies the number field `to` into `value`.
- `behavior.add { value, by }` adds the number field `by`, which may be negative, to `value`.
- Arguments are `alias.field`, like `move`. There are no constants: a number needs a field of its own, as in ADR 0014.
- Both are finished when applied. In a state's `run`, `done` is followed in the same tick and the next state starts its `run` on the next tick, so each one costs a state and a tick.
- A state with `set` or `add` needs `done`, and a system cannot run them. Either would apply them every tick, which depends on the tick rate, where `move` speeds are per second. Both are boot errors.
- A condition that holds on entry skips the state's `run` (ADR 0019), so it skips them too.
- They read and write only the entity's own components. Nothing is allocated.

## Alternatives

| Option | Not chosen because |
| --- | --- |
| Keep `move` only | The realm's workarounds stay: a clock wound back at speed 1000000, a purchase as a move toward zero |
| `enter` effects on a state | Closer to SCXML and StateTree, and no state or tick per effect. Needs a new field in `State` and a list of effects. The author chose behaviors for the smaller change in format |
| Actions of a rule on fields | A rule cannot address one instance (ADR 0010) |
| Constants in the call (`by = -3`) | A second way to name a number beside fields; kept out to stay with ADR 0014 |

## Costs and limits

- A sequence of effects takes one state and one tick each.
- Values are floats: repeated adds can lose precision or overflow to infinity. Nothing checks it in the loop.
- Allowed in a system only by lifting the boot error, which would tie the result to the tick rate.
- The realm fixture now uses `set` for every instant move, so the speed fields `at_once` and `instant` (a million, in eight components) are gone. Its log over 216 000 ticks, 9 127 693 lines, is byte for byte the same, and the time did not change. It uses no `add`: its eating, spending and clocks are moves that last, and adding a price instead would change the game. Constants for `when` (`zero`, `full`, `one`) still need fields of their own, since `when` compares two fields.

## Measured

i5-1135G7, GCC, xmake release, single thread, `run --ticks`, wall time with the process start and the scene boot included. The tree before the change gave 8.46 to 8.63 s for the realm over 216 000 ticks; after it, 8.00 to 8.30 s, five runs each, on the same day. Machine noise is larger than any difference the change could cause, so it only shows that the realm did not get slower.

A scene of 10 000 entities for 600 ticks: two states of `add` that alternate every tick, 0.278 to 0.296 s; one state of `move`, 0.270 to 0.297 s.

Not covered: the benchmark scenes were not checked at their end for the values (the unit tests do that), several component combinations, conditions that hold often, memory use, GCC against Clang.

## Revisit when

- content strings several effects in a row and the extra states hurt (then `enter` effects);
- a game needs `set` or `add` every tick in a system, with a rate;
- a game needs `multiply`, `min` or `max`, or a comparison between the result and a constant;
- profiling shows the `variant` dispatch as a bottleneck.

## Sources

Read on 2026-12-01, from search results; the pages were not read in full.

- [SCXML, `<assign>`](https://www.w3.org/TR/scxml/): assignment is an executable action of a transition or of entering a state.
- [Bedrock entity events, `set_property`](https://learn.microsoft.com/en-us/minecraft/creator/reference/content/entityreference/examples/eventactions/set_property?view=minecraft-bedrock-stable): assignment as an event action. A sum is written as an expression over the current value, with no `add` of its own. The change is applied later.
- [Unreal StateTree](https://dev.epicgames.com/documentation/unreal-engine/overview-of-state-tree-in-unreal-engine): tasks have enter, tick and exit phases; one-time work goes on entering.
