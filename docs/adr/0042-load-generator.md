# 0042. A load generator, and what one server process carries

- Date: 2026-12-03
- Status: the generator is implemented and was run by hand; stage 0 of [ADR 0041](0041-continuous-floors.md). The user chose a configurable receive buffer, which is implemented, tested and measured.

## Decision

`bench/load` runs a real `net::Server` and, in a forked process, real `net::Client`s over loopback: `xmake run load PLAYERS [THINGS]`. Half of the players walk. Players and solid things are spread at 0.05 things per square meter. Joining may take 60 s; after 3 s more, 10 s are measured. Linux only, because it forks; built with the network module.

Alternatives: timing the server's parts in `bench`, which leaves out ENet and the kernel; running `ForgeExten join` by the thousand, each loading the content and drawing nothing that could be counted.

## Measured

i5-1135G7, release, 27 500 things, server and clients on the same machine, one run of each. Milliseconds of a 16.7 ms tick.

Before the change, with the 256 KB that ENet sets:

| players | joined | tick | send | all, mean | all, p99 | ticks/s |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 100 | 100 | 6.2 | 1.3 | 7.6 | 10.7 | 60 |
| 500 | 500 | 4.5 | 2.6 | 7.5 | 10.9 | 60 |
| 1000 | 1000 | 3.1 | 4.1 | 7.8 | 10.0 | 60 |
| 2000 | 1904 in 60 s | 3.1 | 6.9 | 11.4 | 16.3 | 60 |
| 3000 | 2942 in 60 s | 3.3 | 11.6 | 18.4 | 32.0 | 54 |
| 4000 | 2309 in 60 s | 3.1 | 9.5 | 14.7 | 27.7 | 60 |

With the server's receive buffer at 4 MB (measured in a copy first):

| players | joined | send | all, mean | all, p99 | ticks/s | datagrams dropped |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1000 | 1000 in 0.3 s | 4.1 | 8.3 | 12.0 | 60 | 0 |
| 2000 | 2000 in 0.7 s | 7.8 | 12.5 | 18.4 | 60 | 0 |
| 3000 | 3000 in 1.0 s | 12.0 | 17.2 | 29.0 | 58 | 14 745 |
| 4000 | 4000 in 2.8 s | 16.6 | 21.8 | 36.4 | 46 | 217 620 |

- **The receive buffer loses datagrams.** With 2000 players and no things, the kernel counted 850 172 `RcvbufErrors` and 1564 players stayed; with 4 MB, 928 and 2000. The server polls once a tick, and what arrives in between does not fit.
- **About 2000 players** is what one process holds at 60 ticks a second here on average. Past that, sending dominates.
- 100 000 things with 1000 players does not fit: the tick alone is 13 ms, 19.7 ms in all, 51 ticks/s.

## The buffer is a setting

`ServerOptions::receive_buffer`, 4 MiB by default, `serve --receive-buffer KiB`, 0 to leave ENet's 256 KiB, at most 64 MiB. `Server::receive_buffer()` says what the system gave, and the server warns when it is less than asked. A fixed 4 MB was offered; the user chose the setting. The send buffer stays as ENet sets it: nothing measured asks for more.

With the change in the engine, 2000 players and 27 500 things, four runs: 12.2 to 13.6 ms on average, p99 from 16.5 to 28.6 ms, 6 to 64 ticks of 600 over budget, 60 ticks/s. 1000 players: 8.2 ms, p99 10.3. 3000: 58 ticks/s. 4000: 41 ticks/s, all joined. So **2000 is the edge, not a comfortable load**: the tail goes over the budget and varies from run to run.

A third argument adds something: `still` or `cut` scenery ([ADR 0043](0043-scenery-in-bits.md)), `hud` a hud for each player ([ADR 0046](0046-hud-for-clients.md)), `talk` messages ([ADR 0047](0047-messages-for-clients.md)); `off`, the default, nothing. The tables above are `off`.

## Not covered

A real network (loss, latency, MTU); clients on another machine; things that move, which make messages much larger (53 MB/s with 4000 players crowded on 283 m); where the time inside `send` goes (no profiler installed); repeated runs. The low tick time at high load against the high one at low load is probably the processor's clock, not checked.

This machine allows 4 MB (`net.core.rmem_max`); where the limit is lower, the kernel gives less than asked.

## Revisit when

- the server is run over a real network;
- the way of sending changes: measure again;
- datagrams are still dropped below 2000 players on another system.
