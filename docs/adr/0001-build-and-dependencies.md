# 0001. Build setup and phase 1A dependencies

- Date: 2026-11-29
- Status: implemented and tested on one Linux machine

## Decision

- C++23 with `-Wall -Wextra -Wpedantic -Werror`, built with xmake.
- Dependencies come from xrepo, never from the system: Lua 5.4, sol2 3.5.0, doctest 2.5.3 (tests only).
- `add_requireconfs` forces sol2 to use the same Lua 5.4 as the project.
- `xmake f --sanitize=y` turns on AddressSanitizer and UndefinedBehaviorSanitizer. `-fno-sanitize-recover=all` makes UBSan findings fail the run.
- Formatting: `.clang-format`, LLVM base with 4-space indent.
- Vulkan-Hpp is not configured yet. It is planned for phase 1B.

## Alternatives

| Option | Result | Why not chosen |
| --- | --- | --- |
| System Lua 5.4.9 through pkg-config | Built and tested | Version depends on the machine, and the sanitizers do not instrument it |
| Lua 5.5.1 (xrepo default) | Does not compile with sol2 3.5.0 (`unsupported Lua version`, GCC and Clang) | Broken |
| sol2 3.3.0 | Built and tested | No reason to prefer the older release |

## Measured

On xmake 3.1.2, GCC 16.2.1 and Clang 23.1.3, xrepo resolved Lua 5.4.8.

- Build and tests pass in debug, release, with ASan and UBSan, and with Clang.
- An injected unused function fails the build.
- An injected signed overflow fails the test run with sanitizers on.

Not covered: Windows, macOS, Vulkan, sol2 performance, and Lua errors unwinding through C++ objects.

## Risk

lua.org states there will be no further releases of Lua 5.4.

## Revisit when

- sol2 supports Lua 5.5;
- a Lua 5.4 bug or security issue affects the project;
- LuaJIT becomes a requirement;
- a compiler update breaks sol2;
- another platform has to be supported.

## Sources

Read on 2026-11-29.

- [xmake: using official packages](https://xmake.io/guide/package-management/using-official-packages.md)
- [xmake: global interfaces, `add_requireconfs`](https://xmake.io/api/description/global-interfaces.md)
- [xmake: running tests](https://xmake.io/guide/basic-commands/run-tests.md)
- [xmake: built-in policies](https://xmake.io/api/description/builtin-policies.md)
- [Lua version history](https://www.lua.org/versions.html)
- [sol2 repository](https://github.com/ThePhD/sol2)
- [xmake-repo sol2 recipe](https://github.com/xmake-io/xmake-repo/blob/master/packages/s/sol2/xmake.lua)
