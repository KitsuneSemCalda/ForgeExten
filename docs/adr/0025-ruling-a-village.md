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

## Hunger and postures

Decided without asking, and reversible. A first measure showed that hunger cost nothing, so buying grain and field work did not matter and doing nothing was safe.

- In a ruled village the soldiers fight with 3 less attack and guard while the granary has not filled again. The news is repeated quietly every five days, for whoever was too ill to hear it.
- Ordering the wall or training is a posture: it holds through hunger until the other one is ordered.

## Measured

Ten years of play of the red village, one robot per strategy, debug build, this machine:

| Strategy | Raids won | Raids suffered |
| --- | --- | --- |
| Do nothing | 0 | 58 |
| Seek peace | 0 | 44 |
| Joint field work | 0 | 48 |
| Reinforce the wall | 0 | 0 |
| Train and strike | 35 | 12 |
| Always war | 3 | 80 |

- Without a player the village wins 33 and suffers 18.
- 154 to 197 questions in the ten years.
- A first version made the healer wait for the order: the village lost about 110 raids in ten years whatever was chosen. An order now only changes who is healed first.

## Limits

- The robots pick by fixed preferences: no one has judged whether it is fun, and the numbers say only that choices differ.
- Reinforcing the wall once makes the village safe for good, at no cost but never winning a raid.
- Hunger still comes about 17 times a year whatever is chosen: orders change what it does, not how often it comes.
- The board shows the granary, the troops, the envoys and the noble's family, not the wall or the purse.
- No one is born: after about three generations the chair stays empty and nothing more is asked.
- One council has nine options, the most a choice takes.

## Revisit when

- the wall proves to be the only sensible choice;
- orders should change how often the village goes hungry;
- the family should go on for more generations, which needs births in the engine.
