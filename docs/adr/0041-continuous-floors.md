# 0041. Continuous floors: chunks, borders and two rates

- Date: 2026-12-03
- Status: planned. Nothing here is implemented. The user chose the targets and the two rates; the stages below wait for approval.
- Extends [ADR 0037](0037-zones.md): zones stay, as the portals between floors.

## Targets given by the user

Floors of about 10 000 km² (sizes vary), continuous inside, separate maps joined by portals, nothing asleep, about 100 million acting entities per floor.

## Decision (planned)

- A floor is cut into square **chunks** of fixed size. A chunk is the unit of activity and of ownership.
- **Two rates.** A chunk near a player runs at 60 Hz, with hysteresis. Every other chunk runs at 1 Hz, its work spread over the 60 ticks of a second, **without body collisions**. Nothing sleeps.
- **The unit of sharding is the process**, not the machine. The same world runs as processes on one machine or spread over several, by configuration (stated by the user).
- A process owns a set of chunks. Assignment is static at first; moving chunks between processes comes only when a measurement asks for it.
- At a border between processes: one **real** entity with a single writer, and read-only **ghosts** on the neighbor for entities within a ghost distance of the border. Messages to a ghost go to the real one. Authority moves with an extra margin past the border, so an entity walking along it does not flip.
- Effects across a border arrive at least one tick later. This is an exception to [ADR 0019](0019-same-tick-answers.md).

## Measured

i5-1135G7, release, one process, `bench` content (one machine of four states), best of 3 times 20 ticks:

| entities | content | bytes of RSS per entity | ns per entity per tick |
| ---: | --- | ---: | ---: |
| 100 000 | no body | 96 | 22 |
| 1 000 000 | no body | 85 | 22 |
| 4 000 000 | no body | 84 | 22 |
| 100 000 | solid body | 180 | 132 |
| 1 000 000 | solid body | 167 | 303 |

The cost with bodies more than doubles once the set is far larger than the cache.

## Estimated, not measured

For 100 million entities with bodies, 10 000 players, 60 m of radius and one entity each 100 m²:

- Memory: about 17 GB in the engine's world, before network buffers, saves and ghosts.
- All at 60 Hz with collisions: 800 to 1800 cores. Rejected for this reason.
- Near set: at most 1.1 million entities, about 10 to 20 cores.
- Far set at 1 Hz without collisions: about 2 cores. With collisions it would be about 30.

These assume a linear cost, no contention between processes and nothing for ghosts, hand-overs or ENet. A crowd in one place is not helped.

## Alternatives

| Option | Not chosen because |
| --- | --- |
| Everything at 60 Hz | 800 to 1800 cores per floor |
| Far chunks asleep, caught up on arrival | The user wants nothing asleep: one region must be able to act on another |
| Zones only (ADR 0037) | Closed maps; no continuous floor |
| Boundaries that move to balance load, as in BigWorld | Worth it only after static chunks are measured to be uneven |

## What others do

- A BigWorld-derived engine (GECO) divides a space into cells, keeps ghosts of entities near a border that hold only public properties and forward messages to the real one, offloads about once a second with a margin of about 10 m as hysteresis, and moves cell borders to balance load. Read in a [third-party transcription](https://kiddinglife.github.io/2016/05/02/geco-engine-server-component/) (2016), not official BigWorld documentation.
- Star Citizen's developers describe a static mesh as unable to deal with players congregating, and authority transfer as work that took long ([Q&A](https://api.star-citizen.wiki/comm-links/18397), CitizenCon 2951).
- Simulation level of detail lowers the update rate where nobody looks. The paper found on it could not be read (HTTP 403), so no claim rests on it.

SpatialOS documentation could not be fetched.

## What the engine lacks today

- **Ids.** `engine:self` keeps the index in a float, exact only up to 16 777 216 ([ADR 0028](0028-generation-in-ids.md)). A floor of 100 million needs ids that name the process or chunk and fit what content carries. This changes the content and save formats.
- **Ticking a part of the world.** `Game::tick` runs every entity. Rows are not grouped by chunk.
- **Time step.** Behaviors advance by a fixed 1/60 s. At 1 Hz a step must cover 60 ticks, and `when` conditions are seen up to a second late, so the same content does not give the same result at both rates.
- **World-wide events.** Rules and events that reach every entity must be sent to every process, with the tick counters aligned.
- **Between machines.** The link of ADR 0037 is not encrypted, and a process that dies loses what it held.

## Stages

Each stage ends with a measurement and its own ADR.

0. A load generator with real ENet clients on loopback: what one server process carries. Changes no public API.
1. Chunks and the two rates in one process. Done when 1 million entities with 1000 players fit the 16.7 ms tick.
2. Two processes and one border: ghosts, hand-over of any entity, global ids.
3. Many processes on one machine, started by one command.
4. Several machines: encryption and what happens when a process dies.

## Revisit when

- the targets change;
- stage 0 shows that the network, not the simulation, limits a process;
- content cannot tolerate the far rate.
