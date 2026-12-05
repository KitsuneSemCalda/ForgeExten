# 0048. The server and the client apart

- Date: 2026-12-04
- Status: approved by the user, implemented, tested and measured.
- Changes part of [ADR 0007](0007-source-layout.md).

## Context

One executable held every command, so a machine that only ran `serve` needed the graphics libraries. The network code already drew nothing: the mix was `src/main.cpp`, one folder for both ends of the network, and the single program.

## Decision

Two programs, and one package of a game for both.

- `ForgeExten-server` is `ForgeExten serve` alone. It links no SDL3, Vulkan, cgltf, stb, shader or font. `ForgeExten` keeps every command.
- `net` holds what both ends say (`protocol`, `delta`); `server` holds `server`, `interest`, `link` and the command; `client` holds `client`, `playback`, the window (`display`) and `join`; `app` holds what the command lines share. Types moved with their folder: `net::Server` is `server::Server`, `net::Client` is `client::Client`.
- A static library `engine` holds everything that draws nothing; both programs, the tests, `bench` and `load` link it. The linker takes only what each uses.
- The Lua content is not divided: both programs load the same packages, and the fingerprint still checks that they are the same.

## Alternatives

| Alternative | Why not |
| --- | --- |
| One name, `--client=n` for a build without the window | One build or the other, never both; chosen against by the user |
| Only divide the folders | The server would still load the graphics libraries |
| Divide the packages in shared, server and client files | A change of package format with its own design; the user left it for later |
| Each target compiling its own list of files | The shared sources would be compiled once for each program |

Luanti builds its server alone with CMake options `BUILD_CLIENT` and `BUILD_SERVER` ([headless server guide](https://docs.luanti.org/for-engine-devs/compiling/linux-server), read as a search summary).

## Measured

This machine, release, Linux, one build.

| program | size | shared libraries (`ldd` lines) |
| --- | ---: | ---: |
| ForgeExten | 6.6 MB | 53 |
| ForgeExten-server | 1.2 MB | 8 |

No symbol of SDL, Vulkan, `render` or `client` in the debug server.

## Verified

Tests in debug, with ASan and UBSan, and with `--net=n`; a test runs `ForgeExten-server` for 60 ticks on the arena; `join` against it on loopback. Not checked: a machine without graphics libraries installed, the window after the move, Clang, other systems.

## Cost

- `xmake install` installs both programs.
- A user of the network types in C++ has new namespaces.
- Nothing stops a file of `engine` from including a header of `render`: it would fail only when `ForgeExten-server` links.

## Revisit when

- the clients of a game must not have its rules on disk, or the server needs no models;
- a server must be built on a machine without the graphics packages (xmake still resolves them for `ForgeExten`; not checked).
