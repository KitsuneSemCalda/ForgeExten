# AGENTS.md

## Skill routing

Before starting any task, match the request against the tables below. If a row applies, load that skill without waiting for the user to invoke it, and follow its instructions. Say in one line which skill you are using.

- Use the smallest set that covers the task. If more than one row fits, prefer the most specific.
- If none fits, work without a skill.
- If a skill does not exist in your environment, say so and continue without it.
- Loading a skill does not widen the request: an audit stays read-only, and push, merge and publishing still require the user to ask. Commits follow [Commits](#commits).

### Automatic

| When the request is to | Skill |
| --- | --- |
| Write minimal code, use fewer dependencies, or simplify an overly complex proposal | `ponytail` |
| Refactor code structure while preserving behavior | `principled-refactoring` |
| Assess algorithms, data structures, complexity or performance | `algorithmic-project-review` |
| Broadly analyze the project's architecture and implementation | `software-project-analysis` |
| Assess whether the project solves a real problem and is viable as a product | `software-product-review` |
| Quantify the ambition, define scale, milestones and risks | `quantify-ambition` |
| Take a second critical pass over generic or incomplete AI-generated code, design or plans | `anti-ai-mediocrity` |
| Learn the concepts behind the work, not just receive the solution | `learn-from-work` |
| Research in depth, check a disputed claim, or support a decision with evidence | `skeptical-research` |
| Check license and provenance before or after porting external code | `port-provenance` |
| Investigate a crash, segfault or core dump | `diagnose-crash` |
| Audit repository health | `github-project-health` |
| Triage an issue or bug report | `iss-audit` |
| Audit a PR or commit range before merge | `pr-audit` |
| Create or revise the README | `product-readme` |
| Revise prose that sounds AI-written | `humanizer` |

### Only on explicit request

These change the remote repository or consult external services. Route to them only when the user asks for the action itself.

| When the user asks to | Skill |
| --- | --- |
| Implement approved tickets through merge and closure | `github-resolution` |
| Batch Dependabot updates | `pr-bump` |
| Publish a release | `release` |
| Hear from other models or get a second opinion | `claude-council` |

## Project

ForgeExten is a modular engine for creating and running 3D games of any genre. Visual content (models and textures) is registered separately from logic (rules and behaviors), in game packages and mods. No visual editor is planned.

The full vision and open questions are in the Inkdrop note "Forge Exten" (`note:poOgiNcb`, written in Portuguese). Read it before proposing architecture. The registration API and behavior representation of phase 1A are in [ADR 0004](docs/adr/0004-lua-described-content.md). Packages and mods are in [ADR 0005](docs/adr/0005-packages-and-mods.md). Package order uses the engine's red-black tree ([ADR 0006](docs/adr/0006-package-order.md)). Entities are state machines and the world answers their events with rules ([ADR 0010](docs/adr/0010-machines-and-world-rules.md)); field values choose states through `when` ([ADR 0014](docs/adr/0014-state-conditions.md)); text fields hold names that are only shown ([ADR 0015](docs/adr/0015-text-fields.md)). Events carry a number from one entity to another ([ADR 0016](docs/adr/0016-event-values.md)) and messages give them readable log lines ([ADR 0017](docs/adr/0017-messages.md)), dated by tick and world time ([ADR 0018](docs/adr/0018-world-time-in-log.md)) or by the content's calendar ([ADR 0021](docs/adr/0021-calendar.md)), and activities tell every tick what goes on ([ADR 0020](docs/adr/0020-activities.md)). A game is played through roles that content registers, whose choices stop time in the terminal ([ADR 0024](docs/adr/0024-roles-and-choices.md)). In the realm a player rules a village, asked about war, food, family and the sick ([ADR 0025](docs/adr/0025-ruling-a-village.md)). Daily routines are content: the sun marks the hours and rules tell them ([ADR 0022](docs/adr/0022-daily-routines-in-content.md)), and heirs learn their craft step by step ([ADR 0023](docs/adr/0023-apprenticeship.md)). Rules and conditions act within the tick ([ADR 0019](docs/adr/0019-same-tick-answers.md)). Scene entities can have values of their own and rules can reach the entity that emitted an event or the one whose id it carries, which includes a generation so that a new entity at the same index is not hit ([ADR 0027](docs/adr/0027-instances.md), [ADR 0028](docs/adr/0028-generation-in-ids.md)). A player's keys are events for one entity, and `behavior.step` keeps it walking ([ADR 0029](docs/adr/0029-keys-as-events.md)). Round bodies tell the content who touches whom, with ids, and push solid ones apart ([ADR 0030](docs/adr/0030-bodies-and-contacts.md)). The window's camera can follow an entity ([ADR 0031](docs/adr/0031-camera-follow.md)). The window draws lines of text from an embedded font ([ADR 0032](docs/adr/0032-hud-text.md)). A server runs the world and players join over ENet, each with one entity ([ADR 0033](docs/adr/0033-server-and-clients.md)), who is near whom comes from a grid and each tick tells a share of the players ([ADR 0034](docs/adr/0034-interest-grid.md), [ADR 0040](docs/adr/0040-choosing-who-is-near-without-branches.md)), and only what changed since the last snapshot the player acknowledged is sent ([ADR 0035](docs/adr/0035-deltas.md)). A client's window draws 100 ms in the past, between two of those states ([ADR 0045](docs/adr/0045-drawing-in-the-past.md)). Its hud is told as values, about its own entity when the hud is of the controlled type ([ADR 0046](docs/adr/0046-hud-for-clients.md)). Players hear the messages of what happens near them and of what has no place ([ADR 0047](docs/adr/0047-messages-for-clients.md)). A game can be saved between ticks and put back with the same ids ([ADR 0036](docs/adr/0036-saving-the-game.md)). The world can be divided in zones, a process for each, and a player is handed from one to another with a ticket ([ADR 0037](docs/adr/0037-zones.md)). Continuous floors cut in chunks, with ghosts at borders and two tick rates, are planned and not implemented ([ADR 0041](docs/adr/0041-continuous-floors.md)). The server is also a program of its own, `ForgeExten-server`, that links nothing that draws; what both ends say is in `net`, each end in `server` and `client` ([ADR 0048](docs/adr/0048-server-and-client-apart.md)). A load generator measures how many players one server carries ([ADR 0042](docs/adr/0042-load-generator.md)). Scenery, alike things that stand still, is kept as one bit a cell and turns into an entity when a contact asks for it; the window draws it and a server tells its clients which cells changed ([ADR 0043](docs/adr/0043-scenery-in-bits.md)). Fixed bodies have a grid of their own, made again only when one changes ([ADR 0044](docs/adr/0044-a-grid-for-fixed-bodies.md)). The hot loops find an entity's rows once and read fields by column ([ADR 0038](docs/adr/0038-rows-once-per-entity.md)). In the grid of bodies a row of cells takes consecutive buckets ([ADR 0039](docs/adr/0039-rows-of-cells-in-the-body-grid.md)). The world has no end: the tick is only its step counter, and rules spawn entities and add scenes ([ADR 0011](docs/adr/0011-endless-world.md)). Rendering is Vulkan-Hpp and SDL3 ([ADR 0012](docs/adr/0012-rendering.md)). Models are `.glb` files with PNG textures that C++ reads and Lua only names ([ADR 0013](docs/adr/0013-models.md)).

## Tech stack

- C++23 and Lua, integrated through sol2 (`sol.hpp`).
- Vulkan-Hpp as the default renderer.
- Built with xmake.
- spdlog for logging ([ADR 0008](docs/adr/0008-logging.md)).

Lua scripts are loaded at boot to register content and compose behaviors. During gameplay, behaviors run in C++ without consulting the scripts.

## Coding rules

### Language and naming

- Write identifiers, comments, error messages and commit messages in English.
- Use `PascalCase` for types and `snake_case` for functions, variables and file names. Private data members end in `_`.

### Logging

- Log through spdlog, not `printf` or `std::cout`. `AK` is the exception: it uses only the standard library.
- Keep messages written inside the game loop short; spdlog allocates for long ones.

### Data-oriented design

- Game content (components, entities, systems and scenes) is described only in Lua. C++ provides the engine and generic behaviors, never game-specific code.
- This repository holds no game. `ForgeExten new` creates one elsewhere; content used by tests goes in `tests/fixtures/` ([ADR 0009](docs/adr/0009-games-and-skills.md)).
- The skills in `skills/` teach agents to make games and are built into the executable. Update them in the same change that alters the Lua API, the command line or the log messages they describe.
- Adopt AK-style (SerenityOS / Ladybird) building blocks gradually, as they are needed. General building blocks (containers, assertions, utilities) go in the `AK` module: `include/AK/`, `src/AK/`, `tests/AK/`, namespace `AK`. `AK` uses only the standard library and itself. The folder and namespace are the one exception to the `snake_case` naming rule.
- Leave room for optimizations, and implement one when a measurement asks for it.
- Describe objects as entities, components and systems (ECS), and lay them out for data-oriented execution (DOD).
- Components hold data only. Behaviors are free functions or plain data types that process them in batches.
- No virtual calls or per-entity allocation in the game loop.

### Game loop limits (JPL style)

- Reserve capacity at boot and do not allocate after it. The one exception: if entity creation exceeds the reserved capacity, grow the storage and log a warning.
- Every loop has a fixed upper bound, except the main game loop itself.
- No recursion.

### Errors

- Exceptions are allowed during boot, for example for an invalid Lua script.
- No exceptions are thrown inside the game loop.

### Verification

A task is done only when all of these pass:

- The project's code builds with `-Wall -Wextra -Wpedantic -Werror`.
- `xmake test` passes. Every new behavior has a test, written with doctest.
- Tests also pass under AddressSanitizer and UndefinedBehaviorSanitizer.
- C++ code is formatted with `clang-format`, using the `.clang-format` file in the repository.

Warnings are enforced by `xmake.lua`. Tests, sanitizers and formatting run through the commands in [Layout and commands](#layout-and-commands).

### Commits

- Use Conventional Commits, for example `feat(ecs): add sparse set`.
- Commit without being asked once a task passes [Verification](#verification). Push and merge only when the user asks.
- Do not add AI attribution to commits: no `Co-authored-by`, `Assisted-by` or similar lines.

## Research before decisions

Research every technical decision before confirming it as the best choice, including decisions the user suggests. A technical decision is a choice between viable alternatives that affects the code, build or formats. Use the `skeptical-research` skill.

The research must deliver:

- **Alternatives:** at least one real alternative, including keeping what exists or doing nothing.
- **Primary sources:** documentation, headers or code of comparable projects, with links.
- **Prototype or measurement:** for performance or feasibility claims, run a spike on this machine and state what it does not cover.
- **Revisit condition:** what would reopen the decision. Once it is written and the points above are met, stop researching.

If the evidence contradicts the suggested option, say so. The user makes the final call.

### Records

- Write one short ADR per decision in `docs/adr/`, numbered, in English.
- Add a summary in Portuguese to Inkdrop, in the same notebook as the "Forge Exten" note.
- Mark what is true of each decision: planned, implemented, tested or measured. Never describe a planned item as if it existed.

## Working with AI agents

### Autonomy

- Make small, clear changes directly.
- Before changing a public API, the architecture, a dependency or a file format, present a plan and wait for approval.
- Ask for decisions as questions with concrete options (the `AskUserQuestion` tool, where available): show code examples when comparing formats or APIs, and put the recommended option first. This covers the choices that need approval and the choice of what to do next.

### Conduct

- Do only what was asked. Do not add refactors, abstractions or dependencies on your own.
- Before using a sol2, Vulkan-Hpp or xmake API, check it in the documentation or headers of the installed version.
- Report what you ran, what failed and what you did not test.
- Never delete, skip or weaken a test or a warning to make verification pass.

## Layout and commands

The xmake project is at the repository root. Headers are in `include/<module>/`, implementations in `src/<module>/`, tests in `tests/<module>/`, with one `forgeexten::<module>` namespace each (the base library is `AK`) ([ADR 0007](docs/adr/0007-source-layout.md)); game development skills in `skills/<name>/SKILL.md`, and decision records are in `docs/adr/`.

```sh
xmake f -m debug                    # configure
xmake                               # build
xmake run ForgeExten run tests/fixtures/door/packages   # run the door demo until Ctrl+C
xmake run ForgeExten run tests/fixtures/village/packages # run the village demo
xmake run ForgeExten run tests/fixtures/realm/packages   # villages at war and peace
xmake run ForgeExten play tests/fixtures/realm/packages  # rule a village
xmake run ForgeExten run --ticks 600 tests/fixtures/door/packages  # 600 ticks at once
xmake run ForgeExten run --ticks 600 --save door.sav tests/fixtures/door/packages  # and keep it
xmake run ForgeExten run --ticks 900 --load door.sav tests/fixtures/door/packages  # go on from it
xmake install -o ~/.local           # install the executable
xmake test                          # build and run tests
xmake f -c -m debug --sanitize=y -y # enable ASan and UBSan, then run xmake test
                                    # without -y, missing packages make it fail
                                    # and xmake test runs the previous build
xmake f -c -m debug                 # disable them again
xmake f -m debug --net=n            # build without the network module and ENet
xmake run ForgeExten serve tests/fixtures/arena/packages  # a server, port 7777
xmake run ForgeExten join 127.0.0.1 tests/fixtures/arena/packages  # a player
xmake run ForgeExten-server tests/fixtures/arena/packages  # the server alone, nothing that draws
find include src tests bench -name '*.[ch]pp' | xargs clang-format --dry-run -Werror
xmake f -m release && xmake build bench && xmake run bench  # timings, by hand
xmake f -m release && xmake build load && xmake run load 1000  # players over loopback (ADR 0042)
xmake run load 1000 27500 cut  # the same, felling scenery (or still, hud, talk)
```

Current state: C++23, Lua 5.4, sol2 and doctest are configured ([ADR 0001](docs/adr/0001-build-and-dependencies.md)). Milestone 1A is implemented: a sparse set ECS ([ADR 0002](docs/adr/0002-ecs-storage.md)), content registered from Lua ([ADR 0004](docs/adr/0004-lua-described-content.md)), entity state machines with world rules ([ADR 0010](docs/adr/0010-machines-and-world-rules.md)) and a door demo in the terminal. The only input is the choices of `ForgeExten play`. The executable creates games, runs them and installs the skills ([ADR 0009](docs/adr/0009-games-and-skills.md)). `run --window` draws the entities as cubes with Vulkan-Hpp. Building needs `glslc` or `glslangValidator`, and the tests need a Vulkan 1.3 driver.
