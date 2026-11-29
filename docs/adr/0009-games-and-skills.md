# 0009. Game creation and development skills

- Date: 2026-11-29
- Status: approved, implemented and tested on Linux. No agent has been observed using the skills yet.

## Decision

- The engine repository holds no game. The door moved to `tests/fixtures/door/`.
- `ForgeExten new <name>` creates `<name>/packages/<name>/` with a manifest and an empty `init.lua`. The programmer writes the Lua.
- `ForgeExten run [--debug] [packages directory]` runs a game. A game with no scene is valid and exits successfully.
- Four [Agent Skills](https://agentskills.io/specification) live in `skills/` and are built into the executable. `ForgeExten skills install` writes them to `~/.claude/skills/`, replacing its own `SKILL.md` files only.
- The files are embedded with a local xmake rule over `utils.bin2c`.

## Alternatives

| Question | Not chosen |
| --- | --- |
| Making a game | Commands that also add each component and entity; a console that registers content while the engine runs |
| Empty game | Keep `no scene is registered` as a boot error |
| Where skills go | Copied into each game; left in the repository |
| How they are installed | An xmake task; a manual symbolic link |
| Embedding | `#embed`: rejected by GCC 16.2.1 and Clang 23.1.3 in C++23 with `-Wpedantic -Werror` (tried). Stock `utils.bin2c`: names headers after the file, so four `SKILL.md` would collide (read in `rules/utils/bin2c/utils.lua`) |

## Limits

- Skills installed for the user apply to every game, whatever engine version it was made with. Claude Code also prefers them over a project's skill of the same name.
- Only `~/.claude/skills/` is written. `CLAUDE_CONFIG_DIR` and other agents' folders are ignored.
- A skill removed or renamed in a later version stays installed.
- Tests check that the content skill's example loads, not that the rest of the text is true.
- There is no command to add a package or mod.

## Revisit when

- writing Lua by hand proves repetitive enough to justify `add` commands;
- games need to pin an engine version;
- another agent has to be supported.

## Sources

Read on 2026-11-29.

- [Agent Skills specification](https://agentskills.io/specification): frontmatter and layout; it does not define where skills are installed
- [Claude Code skills](https://code.claude.com/docs/en/skills): user and project locations and precedence
- [cargo new](https://doc.rust-lang.org/cargo/commands/cargo-new.html): a comparable project generator
- `rules/utils/bin2c/` of xmake 3.1.2
