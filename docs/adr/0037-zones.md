# 0037. Zones: one process for each part of the world

- Date: 2026-12-02
- Status: approved for the shape (the user chose `register.zone` with scene and neighbors, and handing a player over from server to server with a ticket); the keys `exits` and `arrive`, the protocol and the limits are mine and reversible. Implemented and tested with two processes in one test and by hand with three processes. Not tried over a real network, with many players, or with a process that dies in the middle of a hand-over.
- Builds on [ADR 0033](0033-server-and-clients.md) to [ADR 0036](0036-saving-the-game.md). It is the way past the limit of one thread for one world: a part of the world for each process.

## Context

One `Game` runs on one thread. The measures of ADR 0030 and 0034 put what one process can do with players and bodies at the order of thousands. A world of 10 000 players, as the plan asks, needs several processes, and so a way for a player to go from one to another.

## Decision

- **Content.** `register.zone(name, { scene, neighbors, exits, arrive })`. `scene`: the scene the zone starts with, one zone for each scene. `neighbors`: the zones a player can go to, by name; not itself, not twice. `exits`: an event, emitted by the entity of a player, mapped to a neighbor. `arrive`: an event sent to the entity when it comes in. Needs `register.controls`. Checked at boot: every name exists, every exit is a neighbor and an event that the player's machine emits, `arrive` is an event it hears. The first zone registered is the entry zone. The zones are part of the fingerprint of the content.
- **Process.** `ForgeExten serve --zone NAME --link-key SECRET --link-port N [--link-public] --peer ZONE=LINKHOST:LINKPORT,CLIENTHOST:CLIENTPORT ...`: loads the scene of its zone and serves its players. The link is a second ENet host (`net::Link`): each process connects to its peers, tries again every second, and both sides must prove they have the same key, game (fingerprint), version and different zones before anything else is accepted. The key is sent as it is (a hash of the text), and nothing on the link is encrypted: it is for a private network.
- **Hand-over.** After a tick, the server looks at what its players' entities emitted (`Game::emitted()`). For an exit of this zone it makes a ticket (64 bits from the system's random source), exports the entity (`Game::export_entity`: type, values, state) and sends it over the link to the process of the zone it leads to, which keeps it for 10 seconds. When that process says yes, the player is sent a `redirect` (ticket, host and port of the other process, as configured in `--peer`), its entity is destroyed here and its peer disconnected. If the answer is no, or the process is not linked, the entity stays where it is. The client leaves, connects to the new address and says hello with the ticket; the new process makes the entity (`Game::import_entity`: a new id and generation, the same values and state, nothing emitted), sends it `arrive` and answers with a welcome. A hello with a ticket that nobody holds is refused (`bad_ticket`); a hello with no ticket in a zone that is not the entry zone is refused (`no_entry`). The state of the entity never passes through the client.
- **Client.** On `redirect` it drops the connection, forgets what it knew of the world (the other process has other ticks) and goes on as a new connection; `Client::hops()` counts the times.
- Protocol version 2: `hello` carries the ticket, and `redirect`, `link_hello`, `handoff` and its answers are new, with every field checked like the rest (hosts: letters, digits, `.`, `-` and `_` only).

## Alternatives

| Option | Not chosen because |
| --- | --- |
| The client carries the state, with a signature | The client sees and can replay it; needs a counter and an expiry (the user chose the ticket) |
| A database in the middle | A large dependency and a service to run, for a decision that is still small |
| A gateway that all clients talk to and that talks to the processes | One more process and one more hop for every packet, and it is the same single point that the zones are made to avoid |
| Zones as areas of one scene (a grid of cells for each process) | Entities near a border would need to be in two processes; this version asks the content for floors, which have no such border |
| One process for all zones | The limit of one thread, which is what this is for |

## Limits

- **Trust.** The processes must be on a private network: the key is not secret on the wire and nothing is encrypted. A client cannot forge a ticket unless it guesses 64 random bits, but anyone who can reach a link port and knows the key can hand over entities of any state.
- **In flight.** Between the destroy here and the hello there, the entity exists nowhere but in the other process's table for 10 seconds. A player that does not arrive loses its character, and a process that dies in that time loses it too. There are no accounts to find it again.
- **No border.** What happens near the edge of two zones (seeing across, fighting across) does not exist: a zone is a closed world, and events do not cross.
- **Static.** The peers are set when the process starts; a process that is started later is found by the retry every second; one that goes down and has players handed to it is not detected as gone until its link drops.
- **One hand-over at a time for a player**, and no queue: if the other process is full the answer is no and the player stays.
- **Values that point at other entities** (ids in fields) are stale after a hand-over; the generation makes them harmless.
- **Players.** Entities of a zone that are not players never cross.
- The first zone is where players start: a world with a different entry needs the first zone changed.

## Tested

`tests/net/test_zones_net.cpp`, two servers in one test: a player walks, climbs, and is in the second process with the position it had (`z` equal), the state `idle` that `arrive` gave it, a new id there and nothing left in the first; what it is told after is of the new floor (two rocks and itself) and it can walk there; with no link the player stays where it is; the second floor does not take new players; a ticket that nobody was given gets nobody in; another key or another game does not link; a stranger on the link port that sends a hand-over before the hello is disconnected, and nobody is expected for it; the messages of zones round-trip and the bad ones are refused (hosts with spaces, newlines, non-ASCII, 65 bytes; no ticket; no port; lengths that do not fit); 20 000 random buffers break no decoder. `tests/runtime/test_zones.cpp`: zones and their links; the boot errors (unknown scene, shared scene, unknown or self or twice neighbor, exit that is not a neighbor, an event nobody emits, an arrival nobody hears, no controls); the fingerprint. `tests/runtime/test_save.cpp`: an entity out of a game and into another, as it was, and going on walking; 2000 damaged entities and every cut never break the game. By hand, three processes (two floors and a client): the client joined the first, the second refused it as an entry, and the errors of the command line are clear.

## Revisit when

- the processes are on a network that is not private: encrypt the link (a library) and make the key a real secret;
- a player must not lose its character if a process dies: accounts and a store, or a hand-over that is acknowledged by the player before the old entity goes;
- the world has to be seen across a border, or needs more than one process for one floor (cells);
- the number of peers is large (a map of the zones that is not set by hand).
