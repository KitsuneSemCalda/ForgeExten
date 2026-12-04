# 0047. Messages for the players of a server

- Date: 2026-12-04
- Status: implemented and tested over loopback; the user chose who hears and where it is read. Measured under load. Not seen in a real window.

## Context

Messages ([ADR 0017](0017-messages.md)) tell a game's story in the log of `run`. A client runs no world and heard nothing.

## Decision

Protocol version 6. A reliable message `news`: the index of the content's message, the type of the entity that emitted, the tick, a count from 0 to 8 and the values read when it was emitted (14 + 4n bytes). The client writes the line and the date with its own packages, as `run` does, logs it, and its window keeps the last 6 for 8 seconds in the bottom left corner. The client refuses one that does not fit its content.

- **Who hears:** the player within the interest radius (60 m, x and z) of where the entity was when it emitted; everybody, when it had no `engine:position`. `runtime::EmittedEvent` now carries that position, so that a death is heard where it happened.
- **Not told:** empty messages, activities, and what happened before the player joined.
- **Limits:** the server keeps the last 4096, reserved at boot when the content has messages (about 256 KB), and tells a player at most 8 each turn; what is left of that turn is passed over. A client keeps at most 64 in one poll.

`Server::Stats::news` counts the messages.

## Alternatives

Only what is near (an entity without a place would never be heard); only the player's own entity. Not chosen by the user. Sending written lines was not chosen for the hud ([ADR 0046](0046-hud-for-clients.md)), for the same reasons.

## Tested

`tests/net/test_news_net.cpp`: the message and every truncation; near, far and no place; an empty message; a death; the limit of a turn; what happened before. `tests/render/test_feed.cpp`: the lines of the window.

## Limits

- At each turn a player looks at everything that was said since its last one: many messages and many players cost their product.
- A game with many positionless entities that talk tells everything to everybody.
- The hud and the lines share the room for text of a frame; with a long hud the newest lines would be cut.
- The fingerprint does not cover messages.

## Measured

`xmake run load PLAYERS 27500 talk`: i5-1135G7, release, loopback, two runs. The 27 500 things say a message each time they start to fall; players hear those within 60 m.

| players | all, mean ms: without, with | news messages/s | their payload | ticks/s |
| ---: | --- | ---: | ---: | ---: |
| 1000 | 8.2, 9.0 | 83 000 | 1.5 MB/s | 60 |
| 2000 | 12.5 to 12.6, 14.8 to 14.9 | 166 000 | 3.0 MB/s | 60 |

With 2000 players about 170 to 185 ticks of 600 were over the budget, against 16 or 17 without. That is some 83 messages a second for each player, about half the limit of 8 a turn; how many were lost to the limit in a crowded turn was not counted. ENet headers and acknowledgements are not counted.

## Revisit when

- a game's messages are lost to the limit of a turn;
- the cost shows in a measurement with many players.
