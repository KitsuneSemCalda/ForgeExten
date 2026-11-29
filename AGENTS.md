# AGENTS.md

## Skill routing

Before starting any task, match the request against the tables below. If a row applies, load that skill without waiting for the user to invoke it, and follow its instructions. Say in one line which skill you are using.

- Use the smallest set that covers the task. If more than one row fits, prefer the most specific.
- If none fits, work without a skill.
- If a skill does not exist in your environment, say so and continue without it.
- Loading a skill does not widen the request: an audit stays read-only, and commit, push, merge and publishing still require the user to ask.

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

The full vision and open questions are in the Inkdrop note "Forge Exten" (`note:poOgiNcb`, written in Portuguese). Read it before proposing architecture. The registration API, package formats and behavior representation are not defined yet: do not treat them as decided.

## Tech stack

- C++23 and Lua, integrated through sol2 (`sol.hpp`).
- Vulkan-Hpp as the default renderer.
- Built with xmake.

Lua scripts are loaded at boot to register content and compose behaviors. During gameplay, behaviors run in C++ without consulting the scripts.

## Layout and commands

The xmake project is in `ForgeExten/`. Run commands from inside that directory:

```sh
cd ForgeExten
xmake                  # build
xmake run ForgeExten   # run
```

Current state: only the initial xmake template. C++23, Lua, sol2 and Vulkan-Hpp are not configured in `xmake.lua` yet.
