# Feature Spec: Multi-Suite Runner and `--layer`

**Parent:** @docs/specs/applications/dia/systems/diatestsuites/diatestsuites.md (Feature 1)
**Status:** `Approved` (2026-12-05)
**Plan:** @docs/specs/applications/dia/systems/diatestsuites/multi-suite-runner.plan.md
**Depends on:** nothing. This lands first, while there is still one exe.

## Summary

Teach the DiaCLI that the `googletest` target is a set of **suites**, one per test exe, declared in `pipeline.toml`. Every command that builds or runs `googletest` loops over the selected suites, and the new `--layer` argument selects them. It lands while `GoogleTests` is still the only suite. Feature 2 then adds a suite per peeled exe by editing `pipeline.toml` alone, with no CLI change.

## Problem

`googletest` assumes a single exe throughout the CLI:

- `googletest_runner.py` hardcodes the binary path and `last_run.xml`.
- `shard_runner.py` uses one `out/GoogleTests/` folder.
- `launch.py`, `run.py` and `test.py` special-case `target == "googletest"`.
- `check sanitizer` hardcodes the build and the exe path.
- `docs test-scaffold`, `check spec-sync` and `check debugger-contract` hardcode `Cluiche/Tests/GoogleTests`.
- `diagnose.py` and `Tests/E2E/plugin.py` know only the `GoogleTests` process name.

Peeling off an exe before this lands would silently drop its tests from `dia run googletest`.

## Design

### Suite table (`pipeline.toml`)

```toml
[targets.googletest]
stages = ["compile-code", "deploy"]
full_suite_config = "Release"

[targets.googletest.suites.GoogleTests]          # the only suite until Feature 2 peels
project   = "Cluiche/Tests/GoogleTests/GoogleTests.vcxproj"
exe       = "Cluiche/bin/GoogleTests/{config}/x64/GoogleTests.exe"
layers    = ["core", "dia", "draoi", "cow", "cluiche"]   # shrinks as suites peel off
tests_dir = "Cluiche/Tests/GoogleTests"
owns      = ["Dia", "Draoi", "Cluiche"]                  # source roots whose tests land here
deploy    = [ ... today's list ... ]
```

- Suite keys are the exe names. Each suite has `project`, `exe`, `layers`, `tests_dir`, `owns` and `deploy`.
- `owns` maps a source header to the suite its tests belong in. When several suites match, the longest prefix wins. It is the single source of truth for `test-scaffold`, `spec-sync`, `debugger-contract`, and later `check arch` (Feature 4).
- A target with no `suites` table behaves as today. Other targets are untouched.
- `default_target = "googletest"` and `full_suite_config` keep their meaning.

### Selection

- `--layer` takes `core`, `dia`, `draoi`, `cow` or `cluiche`, as a comma list or a repeated flag.
- `dia` expands to `{core, dia}`.
- A suite is selected if any of its `layers` is requested.
- No `--layer` selects all suites. Feature 5 later narrows this from `--filter`.
- An unknown value fails with the list of valid values.
- `--layer` on a target without suites is an error.

### Commands that gain `--layer`

The argument goes on `dia run`, `dia launch`, `dia test googletest` and `dia check sanitizer`. Nothing else gains a flag:

- `spec-sync`, `debugger-contract` and `test-scaffold` read `owns` and `tests_dir`.
- `diagnose` and E2E read the suite exe names.

### Build, run and results

- **Build.** The selected suites build in declaration order, one MSBuild invocation each, at `/m:2`. Shared libs are already up to date after the first, so they don't rebuild.
- **Run.** Each suite's exe runs in turn with the same `--filter`, `--shards`, `--all` and `--verbose` handling as today. Sharding and timeouts apply per exe. The 300 s timeout message names the exe.
- **Output.** Each suite writes to `Cluiche/out/GoogleTests/<Suite>/`: `last_run.xml` and `shards/`. The CLI then writes a merged `Cluiche/out/GoogleTests/last_run.xml` with one `<testsuites>` holding every suite run this time, each `<testsuite>` tagged with an `exe` attribute.
- **Summary.** One pass/fail summary, with failing tests listed as `<Exe>: Suite.Test`. The exit code is non-zero if any suite failed or crashed.
- **Zero-match runs.** An exe that runs 0 tests under a filter is reported as `skipped (no matching tests)`, not as a failure. If every selected suite runs 0 tests, the command fails with "filter matched no tests".
- **`--no-build`.** If a selected exe is missing, the command fails with that exe's path and the `dia run googletest --layer <its layer>` hint.
- **`dia launch googletest`.** Uses the same loop with no build.

### Process names

`diagnose.py` and `Tests/E2E/plugin.py` derive the googletest process names from the suite `exe` stems instead of the hardcoded `GoogleTests`.

## Acceptance Criteria

1. With the single `GoogleTests` suite, these give the same pass/fail and test count as before the change: `dia run googletest`, `--filter=X`, `--shards N`, `--all`, `--config Release`, `--no-build`, `--build-only`, `dia launch googletest` and `dia test googletest`.
2. `dia run googletest --layer dia` is accepted. While the only suite lists `dia` among its `layers`, it runs that suite.
3. `--layer bogus` fails, listing `core, dia, draoi, cow, cluiche`.
4. With two suites declared (proved in pytest with a fixture `pipeline.toml` and fake exes), the CLI:
   - builds and runs both in order;
   - writes a per-suite `last_run.xml` plus the merged one;
   - prints failures prefixed by exe;
   - exits non-zero if either fails.
5. A suite that runs 0 tests under a filter is reported as skipped. If all suites run 0, the command exits non-zero.
6. Two suites run in separate processes (two terminals, different `--layer`) don't overwrite each other's per-suite results or shard logs.
7. `dia check sanitizer [--layer X]` builds and runs every selected suite under ASan/UBSan. Its result file path is per suite.
8. `dia docs test-scaffold <header>` writes to the `tests_dir` of the suite whose `owns` has the longest prefix match for the header, and prints `dia docs vcxproj-add <SuiteProject> ...`.
9. `dia check spec-sync` and `dia check debugger-contract` find test files through the suites' `tests_dir` values, with no hardcoded `Cluiche/Tests/GoogleTests`.
10. `diagnose` and the E2E plugin recognise every suite exe as a googletest process.
11. Other targets (`cluichetest`, editor and CoW targets) behave exactly as before.

## Tasks

| # | Task | Description |
|---|------|-------------|
| 1 | Suite config | `pipeline_config.py`: parse the `suites` table, `owns` resolution and layer expansion. Fold the single-target form into one implicit suite. Move today's `googletest` keys into `suites.GoogleTests`. Pytest for parse, selection and errors |
| 2 | Runner loop | `googletest_runner.py` and `shard_runner.py`: per-suite paths, sequential loop, merged XML, exe-prefixed summary, zero-match handling. Pytest with fake exes (AC 4-6) |
| 3 | Command wiring | `run.py`, `launch.py` and `test.py`: replace `target == "googletest"` with "target has suites" and add `--layer`. Full run with real GoogleTests for AC 1-2 |
| 4 | Sanitizer | `check.py` sanitizer: loop the suites and take `--layer` (AC 7). Pytest only; don't run the 55-minute sanitizer |
| 5 | Path consumers | `test_scaffold_cmd.py`, spec-sync source dirs, debugger-contract `tests_root`, `diagnose.py`, `Tests/E2E/plugin.py` (AC 8-10) |
| 6 | Proof | `dia test cli` green. One full `dia run googletest --shards 4`, with the test count matching the pre-change count |

## Binding Decisions

| ID | Constraint |
|---|---|
| System goal 2 | One argument only. No new commands or targets |
| PD-009 | Results under `Cluiche/out/GoogleTests/` |
| `/m:2` rule | Suites build one after another |

## Open Design Questions

1. **Merged XML shape.** One `<testsuites>` root with an `exe` attribute per `<testsuite>` is what I propose. Do any consumers parse `last_run.xml`, such as the E2E plugin, the agent loop or DiaConsole? Check them in task 2. If any rely on exact structure, keep it compatible.
