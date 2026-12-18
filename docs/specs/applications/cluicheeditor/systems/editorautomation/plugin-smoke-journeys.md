# Feature Spec: Plug-in Smoke Journeys

**Parent:** @docs/specs/applications/cluicheeditor/systems/editorautomation/editorautomation.md
**Status:** `In Progress` (Approved 2026-12-16, user; AC6 and AC7 open, see plan Task 8)
**Depends on:** Feature 4 (journey runner), Feature 5 (checks, coverage check), Feature 6 (live-game fixture), DiaInspectorDataContract (native `get_state` for inspectors, Done)

## Summary

After this feature every plug-in in the editor has one real-click smoke journey that proves its wiring: the plug-in loads from the UI, one meaningful click or input changes something, and native state (`<plugin>.get_state`) shows the result. The 16 plug-ins listed in `editor_known_gaps.json` are covered, and the file is empty when the feature is Done.

## Problem

Five plug-ins have journeys (ApplicationFlow editor and inspector, Blackboard, Economy, PluginBrowser). Sixteen do not, so a plug-in can ship with a broken UI wiring, a missing `get_state` or a missing deploy rule and nothing fails. EVR-003 requires one UI-path journey per plug-in. Today the Feature 5 coverage check hides the gap behind a known-gaps list.

## Design

### Journey depth (user, 2026-12-16)

Each plug-in gets **one** journey that uses `load_and_register` plus **one real click or input** and asserts the result through `<plugin>.get_state`. Behaviour coverage stays in DiaAPI command tests; the journey proves wiring only. The journey carries the `journey(plugin=..., checks=[...])` marker (EVR-005). Extra checks from Feature 5 (`selection`, `filtering`, `edit_undo_redo`, `no_mutation`) are added only where the click naturally is that check.

### Per-plug-in work

For each plug-in, in this order:

1. **`data-testid` contract.** Every element the journey touches, plus the panel root, has a stable `data-testid`. The contract is listed in the plug-in's module.md and checked by a Vitest test in the plug-in UI.
2. **Native `get_state`.** Plug-ins without a `<plugin>.get_state` action get one, returning the minimum the journey asserts (selection, mode, item count, connection state). Added in the plug-in's existing class; no new Dia header (EAU-003).
3. **Deploy-rule check.** A harness check proves the plug-in's built UI is copied under `bin/CluicheEditor/<Config>/x64/plugins/` by `pipeline.toml`, so a missing `UI/dist/*` rule fails by name.
4. **The journey**, under `Cluiche/Tests/E2E/scenarios/cluicheeditor/<plugin>/`, added to `plans/cluicheeditor/default.json`.
5. **Remove the plug-in from `editor_known_gaps.json`.**

### Tiers

| Tier | Plug-ins | Fixture | Smoke action |
|---|---|---|---|
| A. Plain editors | Hello, Home, OutputConsole, SchemaBrowser, PythonConsole, Pipeline, AssetCatalogue, EntityTemplate, Scene | Feature 5 project fixtures (`small_project`) | Per plug-in, chosen in its task (e.g. SchemaBrowser selects a type; Home opens a recent project; OutputConsole shows a log line) |
| B. Live-game plug-ins | AI, Entity, Perf, AssetRuntime, ScalarField, GameConnection | Feature 6 `game="<app>/<stage>"`; each journey names the game that publishes its data | Select an item, or (GameConnection) disconnect and reconnect with the `reconnect` check |
| C. External-service | Chat | Fake provider (see below) | Send a message, the fake reply appears |

PythonConsole runs a fixed expression (`1+1`) and asserts the output, not arbitrary code (user, 2026-12-16).

### Chat fake provider

DiaChatPlugin talks to an AI backend. The journey replaces the backend with a local fake behind the plug-in's existing provider seam, selected by an automation-only setting, so no network or key is needed. If the seam does not exist, escalate before adding one (ODQ 1).

### Completion rule

Feature 5's coverage check (`python -m editor_coverage coverage`) reports `missing: []`. The known-gaps file stays in the repo so a future plug-in with no journey is `missing`; `DiaAIInspector` is excluded from F7 by decision (2026-12-18).

## Acceptance Criteria

| # | Criterion |
|---|-----------|
| AC1 | Each of the 16 plug-ins has a journey with the `journey` marker, one real click or input, and a native-state assertion through `<plugin>.get_state`. Calling a backend action directly does not count (EVR-003) |
| AC2 | Each plug-in answers `<plugin>.get_state` natively and has its `data-testid` contract in module.md, enforced by a Vitest test |
| AC3 | The deploy-rule check fails by plug-in name when `UI/dist/*` is not copied, and passes for all 21 plug-ins |
| AC4 | Tier B journeys declare their game through the Feature 6 fixture and wait on native data with bounded polls; no fixed sleeps (EVR-002) |
| AC5 | Chat's journey uses a fake provider; no network access or API key is needed |
| AC6 | The coverage check reports no `missing` plug-in. `DiaAIInspector` is excluded from F7 (user, 2026-12-18): it has no UI, and the backlog row 'DiaAIInspector UI' owns its journey. |
| AC7 | `dia test e2e --suite cluicheeditor/default` passes with all new journeys, three runs in a row, each tier B journey serialised on port 9002 |
| AC8 | A journey for a plug-in with a deliberately removed `data-testid` fails with a message naming the missing id (not a timeout) |

## Tasks

| # | Task | Description |
|---|------|-------------|
| 1 | Deploy-rule check | Harness check over all plug-ins; red for any missing `UI/dist/*` copy rule. Fix any it finds |
| 2 | Tier A, group 1: Hello, Home, OutputConsole | `data-testid` contract, `get_state`, journey, known-gap removal |
| 3 | Tier A, group 2: SchemaBrowser, PythonConsole, Pipeline | As above; PythonConsole uses `1+1` |
| 4 | Tier A, group 3: AssetCatalogue, EntityTemplate, Scene | As above, on `small_project` |
| 5 | Tier B, group 1: Entity, AI, Perf | As above, on the Feature 6 fixture |
| 6 | Tier B, group 2: AssetRuntime, ScalarField, GameConnection | As above; GameConnection uses `reconnect` |
| 7 | Tier C: Chat | Fake provider, journey, known-gap removal (gated on ODQ 1) |
| 8 | Close-out | Empty known-gaps file, three-run stability pass, gap audit and edge tests |

Plan: one `plugin-smoke-journeys.plan.md` is created at implementation start.

## Binding Decisions

| Decision | How this feature complies |
|---|---|
| EVR-002 | Pass/fail from native state and `data-testid` DOM checks with bounded waits; screenshots are evidence only |
| EVR-003 / FAC-007 | One journey per plug-in through the UI, checking native state |
| EVR-005 | Journeys are pytest tests with the `journey` marker |
| EAU-002 / EAU-005 | Editor on free localhost ports; tier B game on fixed 9002, journeys serialised (Feature 6) |
| EAU-003 | Plug-in code only (existing classes) and Python. Any new Dia header is escalated first |
| PD-015 | Editor-channel journeys; live-game boundary tests stay with Inspector work |

## Open Design Questions

1. **Chat provider seam.** Does DiaChatPlugin already have a replaceable provider interface selectable under `--automation`? If not, adding one touches plug-in code and a setting; confirm before Task 7.
2. **Plug-ins outside the scanned roots.** The coverage check scans `REGISTER_EDITOR_PLUGIN` in `Dia`, `Cluiche` and `Draoi`. Game-specific plug-ins added later (CoW) are only covered if their root is scanned; decide when the first one lands.
3. **Serial runtime.** Tier B journeys are serial (port 9002), so six more game starts lengthen the default suite. If it passes a reasonable limit, split into a `cluicheeditor/live` suite rather than parallelise.
