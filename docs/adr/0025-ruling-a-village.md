# 0025. In the realm, the player rules a village

- Date: 2026-11-30
- Status: approved in advance, implemented, tested, measured. Content of the realm fixture, plus the entity capacity reserved by the command line.
- Uses ADR 0024.

## Context

The user asked for the realm to be a game: the player is a village's nobility, there is no victory or defeat, and they decide war and peace, hunger and wealth, their family and their people.

## Decision

- Three roles, one per village. `base:seat.ruled` and a council that only sits when ruled keep an unplayed village as it was.
- Questions: a council every 90 days; revenge, hunger, surplus and the sick when they happen, each with a rest before it is brought again; a noble's child once a year on what to learn.
- Orders: war on or peace with a chosen neighbour (breaking a truce is allowed), wall or training, joint field work, levy, buying grain, sending the caravan, who is healed first, an heir's studies and abdication.
- A ruled village no longer declares war, buys grain, sends caravans or takes revenge by itself. Its people still do everything they need to keep living.
- Initial entity capacity is twice the starting scene, at least 64.

## Measured

Ten years of play of the red village, one robot per strategy, debug build, this machine:

| Strategy | Questions | Raids won | Raids suffered |
| --- | --- | --- | --- |
| Train and strike | 166 | 35 | 12 |
| Always war | 181 | 21 | 53 |
| Seek peace, or do nothing | 154 | 0 | 0 |

- Without a player the village wins 33 and suffers 18.
- Played for 45 years, the chair passed twice and questions went on at about 15 a year.
- A first version made the healer wait for the order: the village lost about 110 raids in ten years whatever was chosen. An order now only changes who is healed first.

## Limits

- Hunger comes about 17 times a year whatever is chosen, and nothing happens to those who go hungry. Decisions on food and money change the purse and the granary for a short while only.
- A ruler who stays out of war is never raided successfully, so doing nothing is safe.
- "Reinforce the wall" showed no difference from doing nothing in this measure.
- No one is born: after about three generations the chair stays empty and nothing more is asked.
- One council has nine options, the most a choice takes.
- No test or robot judges whether it is fun.

## Revisit when

- hunger should cost something (health, desertion, weaker walls);
- passivity should carry a risk;
- the family should go on for more generations, which needs births in the engine.
