# Feature Spec: Standard Checks, Fixtures and Evidence

**Parent:** @docs/specs/applications/cluicheeditor/systems/editorautomation/editorautomation.md
**Status:** Approved (2026-12-13, user)
**Plan:** @docs/specs/applications/cluicheeditor/systems/editorautomation/journey-checks-and-evidence.plan.md

## Summary

This feature gives plug-in authors a library of standard checks (load, selection, filtering, edit and undo, and others) and fixed test projects. Every editor journey run produces a JSON evidence report that says plainly whether it passed. A retry can never hide a failure. Journeys stay ordinary pytest files, like every existing E2E scenario. There is no new journey file format (EVR-005).

## Problem

Without shared checks, each plug-in's journeys would cover different ground and be written differently. Without fixed test projects, results depend on whatever is on disk or whether a game is running. The existing harness reports pass or fail per pytest test, plus a log section on failure. It has no per-check record that can tell an environment problem from a product bug, or a passing retry from a clean pass.

## Design

### Journeys are pytest

A journey is a pytest test in `Cluiche/Tests/E2E/scenarios/cluicheeditor/<plugin>/`. It uses Feature 4's fixtures and is marked with:

```python
@pytest.mark.journey(plugin="pluginbrowser", checks=["load_and_register", "no_mutation"], fixture="small_project")
```

The marker is what the evidence report and the coverage check read. Readers (the factory planner, reviewers) get the machine-readable facts from it without a separate format.

### Standard checks (`Cluiche/Tests/E2E/editor_checks.py`)

Each check is a helper function that a journey calls with plug-in specific test IDs and actions:

| Check | What it proves |
|---|---|
| `load_and_register` | The plug-in loads from the UI, its panel appears, its `get_state` answers, and it unloads cleanly |
| `selection` | Clicking an item selects it in the UI and in native state |
| `filtering` | Typing a filter narrows the visible list and leaves native data unchanged |
| `empty_data` | With an empty fixture, the plug-in shows its empty state with no errors in the log |
| `invalid_selection` | Selecting, then deleting, the selected item leaves no stale selection and no error |
| `large_dataset` | With the large fixture, the list renders and a selection works within the normal limit |
| `edit_undo_redo` | An edit through the UI changes native state, undo restores it and redo reapplies it |
| `persistence` | An edit, then save, then reopen through actions keeps the change |
| `no_mutation` | For read-only plug-ins, native state and fixture files are unchanged after the journey |
| `reconnect` | For plug-ins with a game connection, disconnecting and reconnecting recovers. Uses a real CluicheTest started by the existing `app_launcher` |

Plug-ins use the checks that fit their risk; the factory planner picks from this list. Feature 3's scaffold uses `load_and_register`.

### Fixtures

These live in `Cluiche/Tests/E2E/fixtures/editor/`: `empty_project`, `small_project` and `large_project`, each a `.cluicheproj` + `.diagame` + content checked into the repo. A fixture is copied into the run folder before the editor opens it, so a journey can never change the checked-in copy. `no_mutation` compares against that copy.

### Evidence report

Each journey writes `<evidence-dir>/<journey-id>.json`. `<evidence-dir>` defaults to `Cluiche/out/e2e_reports/editor/<run-id>/`. The factory passes `--evidence-dir` under `Cluiche/out/CluicheEditorFactory/` (PD-009). Each run also writes `run.json`, an index with the per-status counts.

| Field | Content |
|---|---|
| `journey`, `plugin`, `checks`, `fixture` | From the marker |
| `revision` | `git rev-parse HEAD`, a dirty flag and a hash of the working-tree diff |
| `config`, `environment` | Build config, Windows build, display scale, CEF version |
| `status` | One of the statuses below |
| `attempts[]` | One entry per attempt with status, duration, failure message, failing step, and artifact paths (screenshot, DOM dump, native responses). Append-only, so a retry never erases the original failure |
| `editor` | Editor stdout log path and session folder path |

| Status | Meaning |
|---|---|
| `passed` | Passed on the first attempt |
| `failed` | A product check failed |
| `flaky` | Failed, then passed on retry. **Counts as not passed** |
| `inconclusive` | The environment failed before the check could run (no `DIA_READY`, editor crashed, DevTools could not connect) |
| `missing` | A plug-in in the editor has no journey (EVR-003 coverage check) |
| `stale` | The evidence revision differs from the revision being judged |

**Retry rule.** By default nothing is retried. `--retries 1` is allowed only for `inconclusive` results. A product failure is never retried into a pass.

**Screenshots** are attached to every failed attempt and to the last step of a pass. They are evidence for a person to look at, never a pass/fail gate (EVR-002).

## Acceptance Criteria

| # | Criterion |
|---|-----------|
| AC1 | Every check in the table exists with a unit test against stub fixtures, and at least `load_and_register`, `no_mutation` and `edit_undo_redo` are used by a real journey |
| AC2 | The three project fixtures load in the editor; a journey that edits leaves the checked-in fixture unchanged |
| AC3 | Each journey writes a report with every field above; `run.json` totals match |
| AC4 | A forced product failure ends as `failed`, and `--retries 1` does not retry it |
| AC5 | A forced environment failure (bad project path) ends as `inconclusive`, and with `--retries 1` a passing retry gives `flaky`, with both attempts kept |
| AC6 | The coverage check reports `missing` for a plug-in with no journey |
| AC7 | A report from an older commit is reported `stale` when judged against HEAD |
| AC8 | No journey or check depends on a screenshot comparison |

## Binding Decisions

| Decision | How this feature complies |
|----------|---------------------------|
| EVR-002 deterministic gates | Checks are native-state and DOM checks; screenshots are evidence only |
| EVR-003 UI path plus native check | Every standard check drives the UI and then confirms native state |
| EVR-005 journeys are pytest | No new journey format; facts come from a pytest marker |
| PD-009 output location | Evidence under `Cluiche/out/` (the factory's folder when it runs) |
| PD-015 tool tiers | Journeys target the Editor; `reconnect` only checks that the editor's connection recovers, not live-game authoring |

## Open Design Questions

1. **Coverage check scope.** Should `missing` apply to every plug-in from day one, or only to plug-ins created or touched after this feature (older ones listed as known gaps)? Recommendation: touched and new only, so the first run is not a wall of `missing`.
2. **Large fixture size.** "Large" should match real use (for example, the CoW asset catalogue). Measure the real size first, then set the fixture to about twice that.
