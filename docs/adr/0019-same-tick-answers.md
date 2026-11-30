# 0019. Causes and effects share a tick

- Date: 2026-11-30
- Status: approved, implemented, tested and measured.
- Amends ADR 0010 and ADR 0014.

## Context

With rules answering on the next tick and one transition per tick, what the log showed as one fact was spread over ticks that meant nothing to the world.

## Decision

- Rules answer an event in the tick it is emitted, including what their answers cause. Events sent from outside are answered by the next `tick()`.
- Each event reaches the rules once a tick. Emitted again after that, it waits for the next tick, with the value it carries.
- Entering a state checks its `when`, and a chain of conditions that hold is followed at once, through at most as many states as the machine has.
- `done` and `run` keep taking one step per tick. Spawns, scenes and removals stay at the end of the tick.
- No recursion: events wait in a list holding each at most once, and the chain of conditions is a loop. Nothing is allocated in the tick.

## Alternatives

| Option | Not chosen because |
| --- | --- |
| Keep the one-tick delay | Spreads one fact over several ticks |
| Rules only, conditions next tick | Prototyped. A decision taken on arrival still took its own tick, and the realm's history test failed until retuned |
| Run to completion, without a limit | SCXML allows such a step never to end |
| A fixed number of rounds | A number with no meaning for content; once per event already bounds the work |
| Delta cycles inside a tick | Would still need a bound, and a second clock |

## Limits

- A tick can do up to as many rounds as there are events.
- Which of two events reaches an entity first now follows the order of emission within the tick, and can decide its state.
- States whose conditions all hold end on a state that depends on how many the machine has.
- A condition that holds on entry skips the state's `run`; its `emit` still happens.
- Breaks the timing that content could rely on.

## Measured

i5-1135G7, GCC 16.2.1, xmake release, best of five. The realm, 216 000 ticks: 1105 ms, against 1026 ms before (about 8% more, and the story differs, so the work is not the same).

Not covered: large worlds, long chains, memory use.

## Revisit when

- content needs an effect on the following tick and `done` is not enough;
- the order of events within a tick causes wrong states;
- profiling shows rule delivery as a bottleneck (rules are scanned once per event).

## Sources

Read on 2026-11-30.

- [SCXML](https://www.w3.org/TR/scxml/), section 3.13 and Appendix D: internal events and eventless transitions are processed within one macrostep, which "may not" terminate (read in part)
- [Bevy observers](https://docs.rs/bevy/latest/bevy/ecs/observer/struct.Observer.html): triggered observers run immediately, nested ones too, with no stated depth limit (read in part)
