# 0045. A client draws a little in the past

- Date: 2026-12-03
- Status: implemented and tested; the user chose the delay. Not seen in a real window, not measured on a real network.

## Context

A server tells each client every third tick ([ADR 0035](0035-deltas.md)). `join --window` drew the newest state, so at 60 frames a second a moving thing stood for two frames and jumped on the third.

## Decision

`net::Playback` draws between two of the states that `net::DeltaReceiver` already holds, 6 ticks (100 ms) behind the newest. Its clock goes one tick a frame and makes up a fifth of its error when a state arrives; it never goes back nor past the newest state, and jumps there when it is more than 30 ticks away. Positions are mixed in a straight line; type and state are those of the earlier state. A thing appears or goes when the clock reaches the state that says so, and one that went farther than 5 m between two states is not drawn on the way. The camera follows what is drawn. No protocol change.

Costs: the player's own entity answers to keys 100 ms later. Scenery changes are applied as they arrive, so a felled piece is gone 100 ms before what felled it gets there, and the entity that a touched piece turns into shows 100 ms after the piece is gone.

## Alternatives

| Option | Not chosen because |
| --- | --- |
| Keep drawing the newest | The jumps |
| 50 ms (one state of room) | Any late or lost state stops what moves |
| 150 ms | Slower to answer; chosen against by the user |
| Extrapolate past the newest | Wrong when a thing stops or turns |
| Predict the player's own entity | Needs the simulation to run on the client |

Valve's Source engine draws 100 ms behind with 20 states a second by default, which bridges one lost state ([Source Multiplayer Networking](https://developer.valvesoftware.com/wiki/Source_Multiplayer_Networking)); [Gaffer On Games](https://gafferongames.com/post/snapshot_interpolation) advises room for two lost ones. Both read as search summaries.

## Tested

`tests/net/test_playback.cpp`, without sockets: a walker moves one tick of way each frame, one lost state does not stop it, silence does, things come, go and jump when their states say so. Not tested: a server slower than 60 ticks a second, jitter of a real network.

## Revisit when

- the delay of the player's own entity is felt as too much (then predict it, or draw it without delay);
- the server's cadence (`snapshot_every`) becomes a setting: the delay should follow it;
- a real network shows stops.
