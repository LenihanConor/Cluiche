# Feature Spec: Test-Suite Boundary Enforcement

**Parent:** @docs/specs/applications/dia/systems/diatestsuites/diatestsuites.md (Feature 4)
**Status:** `Approved` (2026-12-05)
**Depends on:** Feature 1 (suite table). Its rules go live per suite as Feature 2 peels each one off. The final proof needs Features 2 and 3 Done.

## Summary

Extend `dia check arch` with test-suite rules, so no test exe reaches above its layer, and Dia and Draoi tests never touch the application folders. There is no new command and no new flag. The rules run as part of `dia check arch` and appear in its normal output and its `--html` Module Tower. A one-off manual proof then shows the Dia and Draoi exes building and passing with the app folders absent.

## Design

### Layer of a suite

- A suite's layer is its highest entry in `layers`, in the order `core < dia < draoi < cow, cluiche`. `cow` and `cluiche` are both application layers and may not see each other.
- During the migration, `GoogleTests` spans every layer, so it gets no findings.

### Rules (per suite, read from `pipeline.toml` and the suite's vcxproj)

| Rule | Checks | Allowed |
|---|---|---|
| `test.project-ref` | `ProjectReference` entries | Projects in the suite's layer or below (Dia, then Draoi, then that suite's own app) |
| `test.source-root` | `ClCompile` and `ClInclude` paths | Under the suite's `tests_dir` or its own layer's source roots (compiled-in app sources only in that app's suite) |
| `test.include-dir` | `AdditionalIncludeDirectories` | Under its own layer's roots or below, plus `External/` |
| `test.include` | `#include` lines in the suite's test sources | Headers resolving to its own layer or below |
| `test.deploy-src` | `deploy[].src` in the suite entry | Its own layer's roots or below, plus `External/` |
| `test.path-literal` | String literals in Dia and Draoi suite sources naming app folders | None, except `Cluiche/out` and `Cluiche/bin` |

- "Own layer's roots" means `Dia/` for core and dia, `Draoi/` for draoi, and `Cluiche/CoW/` or the Cluiche app folders for the app suites. Every suite may also use `Dia/Tests/` for the shared main and contracts.
- `core` additionally may not reference non-DiaCore-tier Dia projects. The tier list comes from the existing module registry layer data.
- Findings use the existing `check arch` format and exit code. There's no baseline: the rules ship at zero findings. Each peel step in Feature 2 must leave them clean.

### Dia-only checkout proof (one-off, manual)

Do this once, after Features 2 and 3 are Done, on a clean working tree:

1. Rename `Cluiche/CoW`, `Cluiche/CluicheTest`, `Cluiche/CluicheEditor`, `Cluiche/CluicheGameBaseline` and `Cluiche/Assets` aside.
2. Run `dia run googletest --layer dia,draoi --shards 4`.
3. Restore the folders. Record the result in the plan.

The DiaCLI must not fail on a missing project of an **unselected** suite or target. Config loading stays lazy about project paths. Any failure found here is fixed in the CLI, not worked around.

## Acceptance Criteria

1. `dia check arch` reports each rule with the suite name, the file and the offending reference. Prove each rule with a pytest fixture that violates it.
2. On the real tree after each Feature 2 step, `dia check arch` has zero `test.*` findings.
3. Adding an `#include <CoW/...>` to a `DiaTests` source, or a `ProjectReference` to `DraoiTests` from `DiaTests`, makes `dia check arch` fail.
4. A string literal `"Cluiche/Assets/x.json"` in a Dia or Draoi suite source fails `test.path-literal`. The same text in a comment, or `"Cluiche/out/x"`, passes.
5. `CoWTests` referencing a CluicheTest project, or the reverse, fails `test.project-ref`.
6. The one-off proof passes, and its result (exit code and test count) is recorded in the plan.
7. `dia check arch --html` shows test suites in the Module Tower with their findings, using the existing rendering. No new mockup is needed, because it uses the existing finding style.

## Tasks

| # | Task | Description |
|---|------|-------------|
| 1 | Suite model | Load suites, layers and roots in the arch checker. Parse the vcxproj (refs, sources, include dirs) |
| 2 | Rules | The six rules with pytest fixtures (AC 1, 3-5) |
| 3 | Real tree | Run on the current tree and fix any findings (AC 2) |
| 4 | Tower | Suites in the `--html` output (AC 7) |
| 5 | Dia-only proof | Lazy project-path loading in the CLI if needed, then the manual proof (AC 6). Runs after Features 2 and 3 |

## Binding Decisions

| ID | Constraint |
|---|---|
| PD-011 | The rules enforce it for tests |
| System goal 2 | Lives in `dia check arch`. No new command or flag |
| ODQ 2 decision (2026-12-05) | Static rules are the standing guard, plus one manual proof. No repeatable folder-hiding check |

## Open Design Questions

1. **Include resolution cost.** Resolving `#include` lines across ~1,100 files may slow `dia check arch` noticeably. If it adds more than a few seconds, limit `test.include` to a prefix match on the include text (`<CoW/`, `<CluicheTest/`, `<Draoi`) instead of full resolution.
