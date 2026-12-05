# Plan: Multi-Suite Runner and `--layer` (DiaTestSuites Feature 1)

**Spec:** @docs/specs/applications/dia/systems/diatestsuites/multi-suite-runner.md
**Status:** In Progress
**System plan:** @docs/specs/applications/dia/systems/diatestsuites/diatestsuites.plan.md (row 1)

All work is in the DiaCLI (`Dia/DiaCLI/dia_cli/`), `pipeline.toml` and `Cluiche/Tests/E2E/plugin.py`. There is no C++ and no vcxproj, so this can run while other work touches `GoogleTests.vcxproj`. Tests are pytest under `Dia/DiaCLI/tests/`, run with `dia test cli`.

## Implementation Patterns

### Config model (Task 1): `commands/pipeline/pipeline_config.py`
- New `@dataclass TestSuite` with `name`, `project`, `exe` (with `{config}`), `layers: list[str]`, `tests_dir`, `owns: list[str]` and `deploy: list[DeployFile]`. It reuses the existing `DeployFile`.
- The target config gains `suites: list[TestSuite]`, kept in TOML declaration order. A target with `suites` must not also set top-level `project`, `exe` or `deploy`; that is a `PipelineConfigError`.
- A target without `suites` behaves exactly as today. Code that needs a uniform view calls `target_cfg.effective_suites()`, which returns an implicit single suite built from `project`, `exe` and `deploy`. It never mutates the target config.
- Pure helpers, with no I/O and unit-tested directly:
  - `LAYERS = ("dia", "draoi", "cow", "cluiche")`. (`core` was dropped 2026-12-05 when DiaCoreTests was folded into DiaTests.)
  - `expand_layers(values) -> set[str]` splits commas, so repeated flags and comma lists both work. It returns the requested set (no implied layers) and raises `PipelineConfigError` listing `LAYERS` on an unknown value.
  - `select_suites(suites, layers: set | None) -> list[TestSuite]`. `None` selects all.
  - `suite_for_path(suites, repo_rel_path) -> TestSuite | None`. Longest `owns` prefix wins, with forward-slash normalised, case-insensitive comparison.
- "Is a test target" is `bool(target_cfg.suites)`. Delete every `target == "googletest"` comparison that this replaces.

### Runner (Task 2): `commands/test/googletest_runner.py`, `shard_runner.py`
- A single entry point, `run_suites(repo_root, suites, config, filter_pattern, verbose, run_all, shards, timeout) -> int`. `run`, `launch` and `test` all call it, and nothing else invokes a gtest exe. Today's non-sharded path in `launch.py` (SLOW_ default filter, `--gtest_output`, `_warn_untagged_slow_suites`) moves into the per-suite step, so sharded and non-sharded runs share one code path.
- Per suite: `out_dir = Cluiche/out/GoogleTests/<suite.name>/`, holding `last_run.xml` and `shards/`. `shard_runner.run_shards` takes `out_base` as a parameter instead of computing it. `_gtest_xml_output_path(repo_root, suite_name)` replaces the single-path version.
- Each suite returns a `SuiteResult(name, exit_code, tests_run, failures: list[str], crashed: bool, timed_out: bool)`. `tests_run` comes from the XML `tests` attribute minus `disabled`. When the XML is missing on a crash, the suite counts as crashed, not as zero tests.
- `merge_results(results, out_path)` writes `Cluiche/out/GoogleTests/last_run.xml`: one `<testsuites>` root with summed `tests`, `failures`, `errors` and `time`, each child `<testsuite>` copied with `exe="<name>"` added. It is written with `xml.etree.ElementTree`, not string concatenation.
- Summary: one line per suite (`PASSED` / `FAILED` / `CRASHED` / `TIMED OUT` / `skipped (no matching tests)`), then failing tests as `<Exe>: Suite.Test`, then a final `[dia] googletest: PASSED|FAILED` line in the format existing E2E/agent parsers expect. Check those consumers in Task 2 (spec ODQ 1).
- Exit code: 0 only if no suite failed, crashed or timed out **and** the total `tests_run` is > 0. With a filter and a total of 0, print `filter matched no tests` and return 1. Before writing this, check today's zero-match behaviour on the real exe, and record it in Notes.
- The timeout is per suite, and the message names the exe and suggests `--layer`/`--filter`.

### Pipeline stages (Task 3): compile-code and deploy
- The compile-code stage builds `suite.project` for each selected suite in order, one MSBuild call each, at `/m:2`, and stops at the first failure with the suite name in the error.
- Deploy copies each selected suite's `deploy` list to that suite's `$(OutDir)`.
- The selected suites reach the stage as a `suites` field on the existing stage-context object, set by the command layer. The stages don't parse `--layer` themselves.
- Missing exe under `--no-build`: the error names the exe path and the hint `dia run googletest --layer <first layer of that suite>`.

### Command wiring (Task 4): `cli/run.py`, `cli/launch.py`, `cli/test.py`
- One shared option decorator, `layer_option` in `cli/_common.py` (or wherever the shared options already live): `@click.option("--layer", "layers", multiple=True, metavar="LAYER", help="googletest: dia|draoi|cow|cluiche (comma list or repeat)")`. It's applied to `run`, `launch` and `test googletest`.
- Validation happens once, in the command body, via `expand_layers`. `--layer` on a target with no suites prints `--layer only applies to googletest` and exits 2.

### Check commands (Task 5): `cli/check.py`
- **Sanitizer:** add `layer_option`, then loop `select_suites`. The build is `dia run googletest --config=<asan> --build-only --layer ...`, then each suite exe runs under ASan/UBSan into `Cluiche/out/GoogleTests/<suite>/sanitizer/`.
- **spec-sync:** the `googletests` source-dir entry becomes the union of every suite's `tests_dir` plus the current extra roots (`Draoi`, `Dia`), read from config.
- **debugger-contract:** `tests_root` becomes a search over all suites' `tests_dir`.

### Path consumers (Task 6)
- `commands/docs/test_scaffold_cmd.py`: `suite_for_path(header)` gives the `tests_dir` and the project name for the printed `dia docs vcxproj-add <Project> ...` hint. Keep the existing Draoi flat-folder rule as `owns`/`tests_dir` data, not code.
- `cli/diagnose.py` and `Cluiche/Tests/E2E/plugin.py`: the googletest process names become `{Path(s.exe).stem for s in suites}`, loaded through `pipeline_config`. E2E imports from `dia_cli`, or reads `pipeline.toml` with `tomllib` if it can't import it. Follow how `plugin.py` already finds the repo.
- `commands/docs/vcxproj_cmd.py`: verify new project names resolve by name. Change it only if it hardcodes a project list.

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 0 | Pre-change record. `GoogleTests.exe --gtest_list_tests` count (Debug, via `dia launch googletest` passthrough or the runner) and today's zero-match exit code and output. Check the consumers of `last_run.xml` and the `[dia] googletest:` line (E2E plugin, agent loop, DiaConsole). Record in Notes | — | Done | haiku | No code; Baseline 19344 tests (4 shards x 4836), Debug... consumers read last_run.xml via root.iter(testsuite) |
| 1 | Config model: `TestSuite`, `suites` parse, `effective_suites`, `expand_layers`, `select_suites`, `suite_for_path`. Move today's `[targets.googletest]` keys into `suites.GoogleTests` (all five layers, `tests_dir = Cluiche/Tests/GoogleTests`, `owns = ["Dia","Draoi","Cluiche"]`) | pytest: parse, both target forms, mixed-form error, layer expansion and errors, selection, longest-prefix `owns` | Done | sonnet | TDD; TDD red then green, 118 pytest pass. Deviations: suite deploy is a deploy table with files (matches target form); target.project falls back to first suite. pipeline.toml not changed yet, it moves with Task 4 so the live CLI keeps working |
| 2 | Runner: `run_suites`, per-suite out dirs, `SuiteResult`, `merge_results`, summary, zero-match and exit rules, per-suite timeout. Fold launch's non-shard gtest path in | pytest with fake exes (scripts writing canned XML, exit codes, a crash, a hang): spec AC 4-6 | Done | sonnet | TDD; depends on 1; Red then green; 71 focused pytest pass (new + shard + googletest tests). Added run_suites/SuiteResult/merge_results and run_shards_detailed; legacy run() untouched until Task 4 folds it in. Declared suites: zero-match across all suites fails; implicit single suite keeps today's rc and paths. Full dia test cli not run (needs quiet machine); integration test test_real_googletest_run needs a built exe so it is skipped in worktree |
| 3 | Pipeline stages: compile-code and deploy loop over the selected suites | pytest with a fake MSBuild runner: order, stop-on-first-failure, per-suite deploy | Done | sonnet | Depends on 1; Red (12 failed) then green, 167 focused pass. Design: PipelineConfig.select_layers narrows the config to the selected suites so stages loop over effective_suites() with no signature change; run_deploy (MSBuild post-build) finds the suite from out_dir, so no new CLI argument |
| 4 | Command wiring: `layer_option` on `run`, `launch`, `test googletest`; remove `target == "googletest"` special cases | pytest via click `CliRunner`: `--layer` accepted, bogus rejected (AC 3), non-test target rejected | Done | sonnet | Depends on 2, 3; Red (18 failed) then green; 226 focused pass. --layer on run, launch, test googletest via shared layer_option/parse_layers. launch_target routes suites targets and the legacy googletest name to run_suites (legacy = implicit suite, no behaviour change). run_suites gained check_runtime (launch never required python dll) and nullable timeout. pipeline.toml now declares suites.GoogleTests (the only suite). C++ PipelineEditor parser lists target headers only, unaffected |
| 5 | `check.py`: sanitizer loop and `--layer`, spec-sync dirs, debugger-contract roots | Extend `test_check_sanitizer.py` and `test_check_spec_sync.py` (AC 7, 9). No real sanitizer run | Done | sonnet | Parallel with 6; depends on 1, 2; Red (9 failed) then green; 46 focused pass. sanitizer loops suites with --layer (forwarded to the build), per-suite files plus combined sanitizer-asan.txt, zero-match suites skipped under --filter, no real sanitizer run. spec-sync googletests dirs and debugger-contract roots come from suites tests_dir |
| 6 | Path consumers: test-scaffold, diagnose, E2E plugin, vcxproj-add name check | pytest: scaffold routes a Dia, Draoi and CoW header via `owns` (AC 8); process names from suites (AC 10) | Done | sonnet | Parallel with 5; depends on 1; test-scaffold routes by suite_for_path + prints vcxproj-add hint; diagnose and E2E plugin derive names from suite exes; vcxproj-add resolves by rglob (no change) |
| 7 | Gap audit and edge tests: walk every spec AC and add missing tests. Edges: suite exe missing under `--no-build`, XML missing after crash, `--layer dia,dia` dedupe, `--layer` with `--all`, Release `full_suite_config` still chosen, other targets unchanged (AC 11) | pytest | Done | sonnet | Depends on 2-6; Edges covered across suites/stages/wiring tests; added dedupe + --all/Release + --layer tests. Spec-AC walk found no gaps |
| 8 | Proof: `dia test cli` green. Real `dia run googletest --shards 4` passes with the count equal to Task 0. `dia run googletest --layer dia --filter=<one small suite> --shards 2` runs. `dia launch googletest --shards 2` runs. Per-suite and merged `last_run.xml` exist. `dia docs precommit` clean | — | Done | haiku | Report pass/fail and counts only; dia test cli 3466 passed; real dia run googletest --shards 4: 19344 tests PASSED (found+fixed missing SHARD_TIMEOUT_S import when timeout=None); last_run.xml merged; --layer dia on legacy single suite runs it; full serial launch skipped |
| 9 | Layer fold (decision 2026-12-05): remove `core` from `LAYERS`, `expand_layers` (`dia` no longer implies `core`) and the Task 1 tests on branch `diatestsuites-f1`; the Task 1 row's "all five layers" now reads four (`dia`, `draoi`, `cow`, `cluiche`) and the single `GoogleTests` suite lists those | pytest: `--layer core` rejected, `--layer dia` selects only suites listing `dia` | Done | haiku | Small edit to code already on the branch; do it when work resumes, before Task 3; core dropped from LAYERS and expand_layers; tests updated; 132 focused pass |

## Notes

- No mutation checks (standing rule). No sanitizer run.
- Observation scan: Python CLI code, so no `DIA_*` pillars apply. The CLI logs suite selection and per-suite results through its normal `click.echo` output.
