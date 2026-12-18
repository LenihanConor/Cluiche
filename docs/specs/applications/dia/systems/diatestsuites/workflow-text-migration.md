# Feature Spec: Workflow Text Migration

**Parent:** @docs/specs/applications/dia/systems/diatestsuites/diatestsuites.md (Feature 6)
**Status:** `Done` (2026-12-05)
**Depends on:** Features 1-5 Done (documents the final shape).

## Summary

Update the instructions, skills and reference docs so agents and humans use the split well. `dia run googletest` stays correct everywhere, so this is mostly additive:

- iterate with `--layer`, or rely on filter routing;
- name the right project in `dia docs vcxproj-add`;
- know where tests live.

## Design

- **Keep every `dia run googletest` line.** It still works. Add guidance only where iteration happens: "while iterating, scope with `--layer <layer>` or a suite `--filter`; one full `dia run googletest` at close-out."
- **Replace project and path mentions.** `GoogleTests` (as a vcxproj name in `dia docs vcxproj-add`) and `Cluiche/Tests/GoogleTests/<Module>` become the owning suite project and its `tests_dir`. Give the layer → project table once, in the testing guide, and link to it.
- **Files.**
  - `CLAUDE.md`: the DiaCLI table rows for `dia run` and `vcxproj-add`, and the examples.
  - `.claude/skills/`: `gtest`, `build`, `verify`, `tdd`, `dispatch`, `implement`, `cow-mode`, `refactor-*`, `research-*`.
  - `.claude/commands/`: `gen-tests`, `implement`, `refactor`, `research`.
  - `.claude/steering/`: `commands`, `logs`, `structure`, `tech`.
  - `docs/reference/tools/diacli.md`, `docs/reference/testing/writing-tests-guide.md`.
  - `dia scaffold` templates and printed hints that name `GoogleTests`.
  - `.cppcheck-suppressions.xml`: `*/GoogleTests/*` becomes `*/Tests/*` patterns covering the new folders.
- **Memories** that name `GoogleTests` paths (scoped test runs, verification cadence, dia run gotchas) are updated by the main session at close-out. Memories aren't repo files.

## Acceptance Criteria

1. `grep -r "Tests/GoogleTests\|Tests\\\\GoogleTests\|vcxproj-add GoogleTests"` (use `[^M]` after `GoogleTests` so `GoogleTestsMain` does not match) over `CLAUDE.md`, `.claude/`, `docs/reference/` and the `dia_cli` templates returns nothing, except history and archive folders and specs that are already Done.
2. `writing-tests-guide.md` has the layer → suite → project → `tests_dir` table and the iteration guidance. `diacli.md` documents `--layer`, filter routing and the merged results file.
3. CLAUDE.md's DiaCLI table mentions `--layer` in the `dia run` row and adds no new rows.
4. `dia check cppcheck` still suppresses the same test findings (finding count unchanged against a run before the edit).
5. `dia docs precommit` is clean.

## Tasks

| # | Task | Description |
|---|------|-------------|
| 1 | Reference docs | Testing guide table and `diacli.md` (AC 2) |
| 2 | Instructions | CLAUDE.md, skills, commands and steering (AC 1, 3) |
| 3 | Tooling text | Scaffold hints, cppcheck suppressions (AC 4) |
| 4 | Proof | AC 1 grep, cppcheck count, precommit |

## Binding Decisions

| ID | Constraint |
|---|---|
| System goal 1 | `dia run googletest` keeps working. No instruction may require `--layer` |

## Open Design Questions

_None._
