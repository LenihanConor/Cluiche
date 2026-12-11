**Spec:** @docs/specs/applications/dia/systems/diacellfieldbake/fields-and-classes.md
**Status:** In Progress

Build order inside the feature: skeleton, then the per-texel kernel pieces (noise, owner, rings, scalars, classes), then the region bake and queries, then the seam and adapter tests, observability and the golden. Tests live in `Dia/Tests/DiaTests/DiaCellFieldBake/` (run with `--layer dia` filters `CellFieldBake*`); test helpers (hand-built grids, the square test owner) live in `Dia/DiaCellFieldBake/Testing/`.

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Module skeleton: `Dia/DiaCellFieldBake/` project (static lib, modelled on DiaToonShading), module doc, vcxproj + filters, sln entry, DiaTests reference, `dia check deps` | `dia check deps` + `dia check arch` clean; DiaTests builds with one smoke test | Done | sonnet | Raised from haiku: a new top-level project, not a sub-module, so `dia scaffold module` does not cover it; Static lib (layer domain/visual/core), sln + DiaTests wiring, smoke test 1/1 PASSED; deps/arch clean. kMaxPrimary/kMaxSecondary retyped uint32_t after the run (recompiled in task 2). Commit 9767b2093 |
| 2 | Value noise and warp (integer-hash, deterministic), `WarpedPoint`, unit tests | RED-GREEN: noise range, repeatability, seed changes output; AC 16 (owner/class re-derivation part lands with task 8) | Done | sonnet | 14 tests; RED 4 failed on stub, GREEN 15/15; Hash2 checked against independently computed prototype values |
| 3 | `ITexelOwner` + `HexFlatTopOddQOwner` (bounds, closed-form owner, centres) | RED-GREEN: owner of every cell centre is that cell; outside = `kNoOwner`; bounds formula | Done | sonnet | 8 tests (CellFieldBakeOwner), CellFieldBake* 23/23 PASSED; RED = build failure on missing TexelOwner.cpp; deps clean. Commit c8673a676 |
| 4 | Ring table (19-cell neighbourhoods, dedup, edges) | RED-GREEN: interior 19, corner/edge smaller; no duplicates | Done | sonnet | 8 tests, CellFieldBake* 31/31; no RED captured (tests+impl written together; tests brute-force-check counts); commit 58610c732 |
| 5 | Smooth scalars (weights, average) and outside values | RED-GREEN: AC 3, 4 | Done | sonnet | 6 tests, CellFieldBake* 37/37; RED = build failure; commit 579e5308a |
| 6 | Primary class + fractions | RED-GREEN: AC 5 | Done | sonnet | 9 tests, CellFieldBake* 47/47; RED = compile failure C2039; commit a67183bdc |
| 7 | Secondary class, margin, owner | RED-GREEN: AC 6, 7, 8 | Done | sonnet | 11 tests, CellFieldBake* 58/58; RED = compile failure C2039; commit 68e5aea35 |
| 8 | `ComputeTexelGrid`, `BakeRegion`/`Bake`, packed allocation, texel cap, `Hash()`, half-float helpers | RED-GREEN: AC 1, 2, 3, 10 (tile stitching), AC 16 re-derivation | Done | sonnet | 17 tests, CellFieldBake* 75/75; RED = LNK2019 on stubs; commit 89e38d5ef |
| 9 | `OwnerAt` / `SampleAt` | RED-GREEN: AC 11 | Done | sonnet | 11 tests, CellFieldBake* 86/86; RED = C3861; commit d7a3eff3e |
| 10 | Hex-border test and square-grid seam test | AC 9, 13 | Done | sonnet | CellFieldBake* 89/89. Margin normalised by weight sum (user-approved 2026-12-11; spec step 7 text still says raw weights - amend later). AC 9 measured 54.9% / 100%. AC 13 border margin 53-63 on square grid (diamond ring), asserted < 80; commit e26fd4612 |
| 11 | `GatherFromRegistry` adapter | RED-GREEN: AC 12 | Pending | sonnet | Needs the DiaCellLayers project reference |
| 12 | Observability: log channel `CFB`, profile scopes, metrics `cfb.bake_ms` / `cfb.bake_bytes` | AC 15 | Pending | haiku | |
| 13 | Synthetic-grid goldens (Small/Standard/Large × seeds 1–3) + prototype parity capture | AC 14 | Pending | sonnet | Dia tests cannot load CoW worlds; the parity capture against World Generation seed 1 Small needs a CoW-side or tool-side run and the user's sign-off. Confirm the approach with the user before dispatch |
| 14 | Exhaustive test pass: gap audit + edge tests across tasks 2–13 | All `CellFieldBake*` green | Pending | sonnet | Standing close-out rule (no mutation checks) |
