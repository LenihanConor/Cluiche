# Feature Spec: Dia-Owned Fixtures and Contracts

**Parent:** @docs/specs/applications/dia/systems/diatestsuites/diatestsuites.md (Feature 3)
**Status:** `Approved` (2026-12-05)
**Depends on:** Feature 1 (per-suite `deploy`) and Feature 2 task 1 (`Dia::Testing::RepoPath`). Must be Done before Feature 2 task 6.

## Summary

Remove every place a Dia-layer test reads application content, so `DiaCoreTests` and `DiaTests` build and pass with the application folders absent. Dia tests get their own manifest and stage fixtures. The shared debug-panel contracts move into Dia, the producer side. Repo-wide scans stop reaching into app folders.

## Problem

These Dia tests depend on application content today:

- **Deployed CluicheTest data.** The googletest deploy copies CluicheTest's `.diaapp`, `.diagame`, `.diaobservation` and the `DummyStage`, `RigidBody2DTestStage`, `EntityTestStage` and `Animation2DTestStage` files. Dia tests read these, among them `TestManifestLoaderV2`, `TestLiveStateStore`, `TestDebugLayerManagerStages` and `TestGravitySettle`.
- **Contracts under the app tree.** The contracts live in `Cluiche/Tests/Contracts/{debugpanel,valuetooltip}`. Dia C++ tests read them (`TestPanelContract`, `TestTimelineCard`), and so do TypeScript tests in CluicheTest UI and DiaSceneEditor.
- **App-folder scans and paths.**
  - The `TestValueSchemaIntegration` lint scans `Cluiche/Assets`.
  - `TestBuildTrigger` reads an absolute `pipeline.toml` path.
  - Several tests write scratch folders to `Cluiche/out/`. That is a build output, which is allowed.

## Design

- **Manifests and stages.**
  - Dia tests that need them use minimal Dia-owned copies under `Dia/Tests/Fixtures/ApplicationFlow/`, holding only the fields the tests check. Neutral names are fine; `DummyStage` stays.
  - The `DiaCoreTests` and `DiaTests` suite deploy lists copy only from `Dia/` (plus `External/` runtime DLLs).
  - CluicheTest-specific assertions, such as testing the real `cluichetest.diagame`, move to `CluicheTests`.
- **Contracts.**
  - `Cluiche/Tests/Contracts/` moves to `Dia/Tests/Contracts/` with `git mv`.
  - The C++ tests use `RepoPath("Dia/Tests/Contracts/...")`.
  - The TypeScript tests in CluicheTest UI and DiaSceneEditor point at the new path. Apps reading down into Dia is allowed by PD-011.
- **Scans.**
  - The schema lint in `DiaTests` scans `Dia/` and `Draoi/` only.
  - A copy scoped to `Cluiche/Assets` moves to `CluicheTests`, so shipped app schemas stay linted.
- **`Cluiche/Tests/Fixtures/`** (`StageCatalogue`, `WeatherManifest`) stays. It serves the DiaCLI and CoW, not Dia C++ tests. `WeatherManifest` moves with `CoWTests` only if `CoWTests` is its only reader.
- **Scratch output** under `Cluiche/out/` is allowed: it is a build output created on demand (PD-009). Tests must create the parent folder if it is missing.

## Acceptance Criteria

1. No Dia-layer test source has a string literal containing `Cluiche/CoW`, `Cluiche/CluicheTest`, `Cluiche/CluicheEditor`, `Cluiche/CluicheGameBaseline`, `Cluiche/Assets` or `Cluiche/Tests`. That covers both slash styles and excludes comments. `Cluiche/out` and `Cluiche/bin` are allowed.
2. The `DiaCoreTests` and `DiaTests` deploy lists have no `src` under the application folders.
3. Contracts live in `Dia/Tests/Contracts/`. The C++ contract tests and the TypeScript tests (`dia run` for the CluicheTest UI Vitest suite and DiaSceneEditor's) pass against the new path, and nothing still points at `Cluiche/Tests/Contracts`.
4. Every assertion moved off CluicheTest data keeps an equivalent in either `DiaTests` (Dia fixture) or `CluicheTests` (real app data). The plan lists each moved test.
5. Shipped app schemas are still linted, in `CluicheTests`.
6. Each touched test still passes, under scoped `--filter` runs.

## Tasks

| # | Task | Description |
|---|------|-------------|
| 1 | Audit | List every Dia-layer test that reads deployed or app data (grep plus a run with the app deploy entries removed). Record the list in the plan |
| 2 | Fixtures | Create `Dia/Tests/Fixtures/ApplicationFlow/`, repoint the tests, split CluicheTest-specific assertions out to `CluicheTests` (or a marked list for Feature 2 task 5 if `CluicheTests` doesn't exist yet). Trim the Dia suites' deploy lists |
| 3 | Contracts | `git mv` to `Dia/Tests/Contracts/`. Update the C++ and TypeScript readers. Run both test sets |
| 4 | Scans and paths | Scope the schema lint and add the `CluicheTests` copy. Fix `TestBuildTrigger` and any other absolute or app paths |
| 5 | Proof | AC 1 grep clean. Scoped runs of every touched test |

## Binding Decisions

| ID | Constraint |
|---|---|
| PD-011 | Dia tests read only Dia content. Apps may read Dia's contracts |
| PD-009 | Scratch output under `Cluiche/out/` is allowed |

## Open Design Questions

_None._ The design follows directly from the layer rule.
