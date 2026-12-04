# 0046. The hud of a client is told as values

- Date: 2026-12-03
- Status: implemented and tested over loopback; the user chose values over text. Not seen in a real window, traffic and server cost not measured.

## Context

A client runs no world, so `join --window` had no hud ([ADR 0032](0032-hud-text.md), [ADR 0033](0033-server-and-clients.md)).

## Decision

Protocol version 5. A reliable message `hud`: a count from 0 to 64 and that many 32-bit floats, one for each field of the hud's lines in order (2 + 4n bytes). The client writes the lines with the texts of its own packages, with the same code as the game (`runtime::write_sentence`). A count of 0 hides it; a hud with no field is fixed text, shown while joined.

- **About whom:** a hud of the type that `register.controls` names is about the player's own entity; of another type, about the first of it by index, as in `run`, the same for every player.
- **When:** at the player's turn (at most 20 times a second), only if what is seen changed: numbers are shown without decimals, so 7.5 to 7.9 sends nothing.
- Only the fields the hud names leave the server. The last values told are kept per place, 256 bytes, reserved at boot.

`Server::Stats::huds` counts the messages. The client does not check that its hud is the server's: with different packages and as many fields, the labels would be wrong, since the fingerprint does not cover the hud.

## Alternative

The server sends the written lines: simpler for the client, larger messages (up to 8 lines of text) and more work on the server. Not chosen by the user.

## Tested

`tests/net/test_hud_net.cpp`: the message and every truncation, two players with their own values, nothing sent for a change that cannot be seen, an entity that is gone, a hud of another type, fixed text, no hud.

## Revisit when

- a hud must show something of another entity chosen per player;
- a value that changes every turn for many players weighs on the traffic.
