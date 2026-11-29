# 0008. Logging with spdlog

- Date: 2026-11-29
- Status: approved, implemented and tested.

## Decision

- The engine and the demo log through spdlog 1.17.0 from xrepo, built as a library (`header_only = false`), with its bundled fmt and the default logger.
- The default logger is set up at boot. Synchronous mode.
- The demo logs events at `info` and component state at `debug`, shown with `--debug`.
- Messages written inside the game loop stay short: spdlog allocates for long ones.
- `AK` does not use spdlog, since it depends only on the standard library. `VERIFY` keeps writing to `stderr`.
- `SOL_PRINT_ERRORS=0` stops sol2 from printing script errors that the engine already reports.

## Alternatives

| Option | For | Against |
| --- | --- | --- |
| Own logger in `AK` over `std::format_to_n` | Never allocates; no dependency | Levels, colors and files to write; long messages are cut |
| quill 13.1 | Fastest call | Allocated while its queue grew; slow to compile |
| `std::println` | No dependency | No levels; can throw |

## Measured

Spike on an i5-1135G7, GCC 16.2.1, xmake release mode, one thread, writing to `/dev/null`. Allocations counted through `malloc` and `realloc`.

| Option | ns per call | Allocations, 10 000 short messages | Allocations, 100 messages of 600 characters | Compile one file, s |
| --- | --- | --- | --- | --- |
| spdlog | 160 to 176 | 0 | 300 | 1.8 |
| spdlog asynchronous | 290 to 334 | 10 | 200 | 1.8 |
| quill | 29 | 260 | 0 | 12.6 |
| Own buffer | 74 to 105 | 0 | 0 | 3.5 |
| `std::println` | 72 to 82 | 0 | 0 | 3.5 |

Not covered: Clang timings, a color terminal, quill with a bounded queue, log files, and several threads.

The allocation test of the game loop counts `operator new` only, so it would not see fmt allocating.

## Revisit when

- something in the loop needs messages longer than about 250 characters, or many per tick;
- profiling shows logging as a cost;
- the engine gains threads.

## Sources

Read on 2026-11-29.

- [spdlog](https://github.com/gabime/spdlog)
- [spdlog error handling](https://github.com/gabime/spdlog/wiki/Error-handling)
- [spdlog asynchronous logging](https://github.com/gabime/spdlog/wiki/Asynchronous-logging)
- [quill](https://github.com/odygrd/quill)
- [cppreference `std::println`](https://en.cppreference.com/w/cpp/io/println)
