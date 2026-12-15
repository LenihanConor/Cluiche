**Spec:** @docs/specs/applications/cluicheeditor/systems/editorautomation/journey-checks-and-evidence.md
**Status:** In Progress

Prerequisite Done: editor-journey-runner (fixtures `editor_app`/`editor_client`/`editor_ui` in `Cluiche/Tests/E2E/plugin.py`, `editor_ui.py`, `editor_native.py`, `editor_process.py`).
Open Design Qs (spec): coverage scope defaults to "touched and new only" (task 7, known-gaps list); large fixture size measured in task 2.

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Evidence core `Cluiche/Tests/E2E/editor_evidence.py`: `journey` marker registration, report writer (all spec fields incl. revision = HEAD + dirty flag + working-tree-diff hash, config/environment, append-only `attempts[]`, editor log + session paths), status resolution (passed/failed/flaky/inconclusive), `run.json` index with per-status counts, `--evidence-dir` and `--retries` options, retry rule (retry only inconclusive) | RED-GREEN: pytester tests for AC3, AC4, AC5, AC7 (stale) with stub editor | Done | sonnet | 9 tests (RED 6 failed, GREEN 36 across editor suites). Artifacts null until task 5. Judge on JSON, not exit code (flaky exits 0). Hook into `plugin.py` makereport/`EditorInconclusive`; do not break existing editor tests |
| 2 | Fixtures `Cluiche/Tests/E2E/fixtures/editor/{empty,small,large}_project` (`.cluicheproj` + `.diagame` + content), copy-to-run-folder helper, `editor_app` opens the marker's fixture | AC2: three fixtures load in the editor; editing journey leaves checked-in copy unchanged | Pending | sonnet | Measure CoW asset catalogue size first, large = ~2x |
| 3 | `editor_checks.py` part A: `load_and_register`, `no_mutation`, `edit_undo_redo`, `selection` | Unit tests vs stub UI/native fixtures (AC1) | Pending | sonnet | Every check drives UI then confirms native state (EVR-003); no screenshot comparison (AC8) |
| 4 | `editor_checks.py` part B: `filtering`, `empty_data`, `invalid_selection`, `large_dataset`, `persistence`, `reconnect` | Unit tests vs stub fixtures (AC1) | Pending | sonnet | `reconnect` uses real CluicheTest via `app_launcher` |
| 5 | Screenshots on every failed attempt and last step of a pass (evidence only, never a gate) | Stub test: artifact paths in attempts[] | Pending | sonnet | |
| 6 | Real journeys: convert Plugin Browser journey to the marker + `load_and_register`; add `no_mutation` and `edit_undo_redo` journeys on real plug-ins | AC1 real use; `dia test e2e --suite cluicheeditor/default` passes, report written | Pending | sonnet | May need `dia pipeline --target cluicheeditor` |
| 7 | Coverage check: `missing` for plug-ins with no journey (touched/new only, known-gaps list), `stale` judgement against HEAD, CLI entry | AC6, AC7 | Pending | sonnet | |
| 8 | Forced-failure proofs against real editor: product failure -> `failed` no retry; bad project path -> `inconclusive`, `--retries 1` pass -> `flaky` with both attempts | AC4, AC5 | Pending | sonnet | |
| 9 | Spec housekeeping + gap audit and edge tests (exhaustive pass) | `/gen-tests` audit; AC8 grep | Pending | sonnet | Each gap: fix, promote or drop |
