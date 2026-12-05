# System Spec: DiaTestSuites

**Parent:** @docs/specs/applications/dia/dia.md
**Status:** `Approved` (2026-12-05)
**Research:** docs/research/googletest_split/summary.md
**Plan:** @docs/specs/applications/dia/systems/diatestsuites/diatestsuites.plan.md

## Summary

Replace the single `GoogleTests.exe` with five test exes, one per layer: `DiaCoreTests`, `DiaTests`, `DraoiTests`, `CoWTests` and `CluicheTests`. A shared `GoogleTestsMain` static lib supplies the main, the PCH and the fixtures. `googletest` stays the only DiaCLI test target. A new `--layer` argument scopes it to one or more exes. `--filter` with no `--layer` picks the exes from a suite-to-exe index. The Dia and Draoi test exes live in `Dia/` and `Draoi/`, and they build and pass with the application folders absent.

## Problem

All 1,123 test sources (~400k lines, 104 project references, 51 app sources compiled in) build into one exe. This causes three problems:

- **Compile fan-out.** A CoW test edit recompiles and relinks the whole exe. A broken or half-edited CoW file blocks every Dia test run.
- **No parallel agents.** One output folder means two agents fight over the exe, the pdb and `last_run.xml`.
- **Hidden layer leaks.** Dia tests can quietly depend on application assets and paths. Twelve Dia-layer test files already read CluicheTest manifests or `Cluiche/` paths, and nothing enforces PD-011 for tests.

## Goals

1. **No lost functionality.** Every capability of today's `googletest` target keeps working with the same commands and flags: `--filter`, `--shards`, `--all` (SLOW_), `--verbose`, `--config`, `--no-build`, `--build-only`, the Release full suite, `last_run.xml` results, `dia check sanitizer`, `dia check spec-sync`, `dia docs test-scaffold`, E2E/diagnose process detection, PipelineEditor builds and deploy. `dia run googletest` with no new arguments builds and runs everything, as today.
2. **No more CLI surface than one argument.** No new commands and no new targets. The only additions are a `--layer` argument on commands that already take `googletest`, plus automatic exe selection from `--filter`.
3. **Dia independent of CoW:**
   - `--layer dia` compiles and links no Draoi or application code.
   - A Dia agent and a CoW agent can build and run their exes at the same time without output collisions.
   - The Dia and Draoi test exes build and pass in a checkout without the application folders (`Cluiche/CoW`, `Cluiche/CluicheTest`, `Cluiche/CluicheEditor`, `Cluiche/CluicheGameBaseline`, `Cluiche/Assets`).
   - `dia check arch` enforces all of this.
4. **Faster inner loop.** A test edit in one layer rebuilds only that layer's exe.

## Non-Goals

1. Isolating shared libs. Dia and Draoi libs still build into one `sharedlibs` folder, so two agents rebuilding the same lib still collide. Full isolation needs DiaCLI worktree support, which is a separate problem.
2. Changing MSBuild parallelism. `/m:2` stays.
3. Widening the PCH. Measure it per exe after the split and treat any change as a follow-up.
4. Rewriting or removing tests. Every test moves; none is dropped or disabled.
5. Exes per module. Five exes, no more.

## Features

| # | Feature | Spec | Status |
|---|---------|------|--------|
| 1 | **Multi-suite runner and `--layer`.** `googletest` becomes a suite table in `pipeline.toml` (project, exe, layers, tests_dir, owns, deploy). `--layer` on `run`, `launch`, `test googletest` and `check sanitizer`. Per-suite output, merged results, zero-match exes skipped. `test-scaffold`, `spec-sync`, `debugger-contract`, diagnose and E2E read the suite table. Lands with one suite | [multi-suite-runner.md](multi-suite-runner.md) | Approved |
| 2 | **Shared main and peel-off migration.** `GoogleTestsMain` lib with `TestPaths.h`. Exes peel off one per commit: DiaCore → Draoi → CoW → Cluiche, then the remainder becomes `DiaTests`. Helpers go to `<Module>/Testing/`. Test count is checked against a baseline at every step | [peel-off-migration.md](peel-off-migration.md) | Approved |
| 3 | **Dia-owned fixtures and contracts.** Dia tests stop reading CluicheTest data and use `Dia/Tests/Fixtures/`. Contracts move to `Dia/Tests/Contracts/`. App-folder scans are scoped. The Dia suites' deploy lists are Dia-only | [dia-owned-fixtures.md](dia-owned-fixtures.md) | Approved |
| 4 | **Boundary enforcement.** Six `test.*` rules in `dia check arch` (project refs, sources, include dirs, includes, deploy sources, path literals). Plus the one-off Dia-only-checkout proof | [boundary-enforcement.md](boundary-enforcement.md) | Approved |
| 5 | **Filter auto-routing.** A suite-to-exe index from `--gtest_list_tests`. `--filter` without `--layer` narrows only on known suites, otherwise builds everything | [filter-auto-routing.md](filter-auto-routing.md) | Approved |
| 6 | **Workflow text migration.** CLAUDE.md, skills, commands, steering, reference docs, scaffold hints and cppcheck suppressions. `dia run googletest` stays valid everywhere | [workflow-text-migration.md](workflow-text-migration.md) | Approved |

Build order: 1 → 2 (tasks 0-5) → 3 → 2 (tasks 6-7) → 4 → 5 → 6. Feature 1 lands first so each peeled exe is picked up by `dia run googletest` straight away. Feature 4's rules apply to each suite as it peels off. Feature 5 is the only optional one: `--layer` alone meets every goal.

## Architecture

### Exes

| Exe | Lives in | Contents | May reference |
|---|---|---|---|
| `DiaCoreTests` | `Dia/Tests/DiaCoreTests/` | Core, Maths, Containers, Geometry, Streams | DiaCore-tier libs |
| `DiaTests` | `Dia/Tests/DiaTests/` | The rest of Dia (systems, VisualDebuggers, Editor, DebugServer, Pipeline) | Dia libs |
| `DraoiTests` | `Draoi/Tests/DraoiTests/` | Draoi packages | Dia + Draoi libs |
| `CoWTests` | `Cluiche/CoW/Tests/` (ODQ 1) | CoW, including the 33 CoW sources compiled in today | Dia + Draoi + CoW |
| `CluicheTests` | `Cluiche/Tests/CluicheTests/` | CluicheTest, CluicheEditor, CluicheGameBaseline, Integration | Dia + Draoi + those apps |
| `GoogleTestsMain` (lib) | `Dia/Tests/GoogleTestsMain/` | `Main.cpp`, gtest PCH, shared `Fixtures/`, `DIA_*_DEATH` macros | DiaCore + gtest |

The Dia and Draoi exes move out of `Cluiche/` because a Dia-only checkout must not need any application folder. Binaries still go to `Cluiche/bin/<Exe>/` and results to `Cluiche/out/GoogleTests/<Exe>/`, per PD-008/PD-009. Those are build outputs, created on build, not checkout content.

### CLI shape

```
dia run googletest                                 # all five, as today
dia run googletest --layer dia                     # DiaCoreTests + DiaTests
dia run googletest --layer core                    # DiaCoreTests only
dia run googletest --layer dia,draoi               # comma list or repeated flag
dia run googletest --filter="Weather*"             # index picks the exes (Feature 4)
dia run googletest --layer cow --filter="Weather*"
dia launch googletest --layer draoi
dia check sanitizer --layer dia
```

- `--layer` values: `core`, `dia` (= core + dia), `draoi`, `cow`, `cluiche`. An unknown value is an error that lists the valid ones.
- `--layer` scopes selection only. It never builds higher layers. Building a lower-layer lib that the exe references is normal MSBuild behaviour.
- Exes run one after another. The `--shards` count applies within each exe. The full suite stays Release (`full_suite_config`).
- Results: each exe writes `Cluiche/out/GoogleTests/<Exe>/last_run.xml`. The CLI merges the exes from this run into `Cluiche/out/GoogleTests/last_run.xml` and prints one pass/fail summary that names the failing exe per test.
- An exe with zero tests matching the filter is skipped, not counted as a failure. If no exe matches at all, the run fails (as an empty filter does today).

### pipeline.toml

`[targets.googletest]` keeps `default_target`, `stages` and `full_suite_config`. It gains a `[targets.googletest.suites.<layer>]` table per exe with `project`, `exe`, `layer` and its own `deploy` list. The single top-level deploy list goes away. Each exe deploys only its own layer's assets.

## Binding Decisions

| ID | Decision | How it constrains this system |
|---|---|---|
| PD-006 | Visual Studio project files are the source of truth | Five new vcxproj files plus filters are hand-maintained. `dia docs vcxproj-add` must take the new project names |
| PD-008 | `Directory.Build.props` owns OutDir and IntDir | New test projects must not override them. Per-exe output separation comes from the project name, not per-project paths |
| PD-009 | Generated output under `Cluiche/out/<AppName>/` | Per-exe results live under `Cluiche/out/GoogleTests/<Exe>/` |
| PD-011 | Layer dependencies point down only | Each test exe obeys the same rule as the code it tests. Feature 5 enforces it |
| Standing rule (test utilities) | Test helpers ship in `<Module>/Testing/`, not in GoogleTests | Cross-folder helpers (`ValueSchemaTestSupport.h`, `RampTestSupport.h`, `HexTopologyToCellGridDesc.h`, `WorldStepTestRig.h`, `WorldStepSaveRig.h`) move to their module's `Testing/` folder, not into a test exe |
| Standing rule (`/m:2`) | MSBuild parallelism stays `/m:2` | Exes build one after another, with no parallel exe builds inside one `dia run` |

## Resolved Decisions (2026-12-05, feature interview)

1. `CoWTests` lives in `Cluiche/CoW/Tests/`, next to the game.
2. Dia-only checkout: the static `dia check arch` rules are the standing guard, plus one manual proof with the app folders renamed. No repeatable folder-hiding check.
3. Filter routing is kept as proposed: narrow only on known suites, and an unknown suite builds everything.
4. The migration peels off one exe per commit. No atomic move.
5. `dia check spec-sync` gets no `--layer`. It reads the suite table's `tests_dir` values instead.

## Open Design Questions (as raised at system approval; answered above)

1. **Where does `CoWTests` live?** `Cluiche/CoW/Tests/` puts the tests next to their game, so a future game repo carries its own tests. `Cluiche/Tests/CoWTests/` keeps every app test exe under one folder. Recommendation: next to the game.
2. **How is the Dia-only checkout proved and kept true?** The DiaCLI can't use worktrees, so an automated "build with apps deleted" check is awkward. Proposal: Feature 5's static rules (no reference, include, deploy source or path literal under app folders) are the standing guard. Prove it once by hand: rename the app folders, then run `dia run googletest --layer dia,draoi`. Decide whether that one-off proof is enough or a repeatable check is wanted.
3. **Is the suite index trustworthy enough to skip exes?** The index can go stale when someone adds a suite in a file whose exe has not been rebuilt since. Proposal: when the filter names a suite the index doesn't know, build everything and refresh the index. Only a known suite narrows the build. If this is still too surprising in practice, Feature 4 can be dropped without losing any goal.

## Baseline Before Feature 1

Measure once, on a quiet tree (land the in-flight weather work that touches `GoogleTests.vcxproj` first):

- A clean build.
- One test .cpp touched.
- One popular Dia header touched (e.g. `StringCRC.h`).

Use the MSBuild performance summary. Repeat after Feature 3 to show the inner-loop saving.
