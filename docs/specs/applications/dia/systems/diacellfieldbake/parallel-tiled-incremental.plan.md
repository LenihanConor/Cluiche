**Spec:** @docs/specs/applications/dia/systems/diacellfieldbake/parallel-tiled-incremental.md
**Status:** In Progress

Code lives in `Dia/DiaCellFieldBake/`, tests in `Dia/Tests/DiaTests/DiaCellFieldBake/` (iterate with `dia run googletest --layer dia --filter="CellFieldBake*"`). Executor comes from `Dia/DiaParallelExecutor/` (`IParallelExecutor`, `SerialExecutor`). Build order follows the spec; task 9 (post-pass hook) threads through tasks 2, 4, 5 and 3, so its tests extend those suites. Tasks 1-3 and 7 are batch-eligible; 4-6 and 8-10 verify solo (RED-GREEN).

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Tile keys, rect clipping, `TileSink`, `StitchSink` | RED-GREEN: AC 2, 3 | Done | sonnet | 9 tests, CellFieldBake* 147/147; RED = LNK2019 on ComputeTileGrid; AllocateFields helper extracted from BakeRegion; commit 6a5fa9581 |
| 2 | `BakeWorld` over `IParallelExecutor` with `ProgressFn` | RED-GREEN: AC 1, 4 | Done | sonnet | serial oracle; needs DiaParallelExecutor project reference; 5 tests, CellFieldBake* 152/152; RED = unresolved BakeWorld; test-local ThreadedTestExecutor in Testing/; progress serialised by mutex; commit 89b2541ba |
| 3 | `ResolutionPolicy` / `ChooseTexelsPerUnit` | AC 6 | Done | haiku | 8 tests, CellFieldBake* 160/160; suite renamed so the CellFieldBake* filter matches; ByteSize test uses a real Bake; Small/Standard/Large extents are placeholders until task 8; commit 8a144cfd0 |
| 4 | `AffectedRect` + dilation rule | RED-GREEN: AC 7 | Done | sonnet | risky part: brute-force tested; 8 tests (2 SLOW_ brute-force, ~18 s each); smallest slack 12 texels (~2 units) at T=6; extraRadius/margin optional params; commit 81e612428 |
| 5 | `BakedWorld`: `Bake`, `RebakeBegin`, pending set | RED-GREEN: AC 5, 8, 9 | Done | sonnet | 7 tests, CellFieldBake* 173/173; RED = RebakeBegin stub 6/7 failed; tile table is unique_ptr arrays (DynamicArrayC is fixed capacity); pending tiles checked tile-by-tile vs fresh Bake; commit 1bb04b4ed |
| 6 | `Commit`, `DiscardPending`, changed rect | RED-GREEN: AC 10 | Done | sonnet | 5 tests, CellFieldBake* 178/178; RED = Commit stub; Commit returns bounding rect of committed tiles; TODO(task 9) marks post-pass forwarding; commit ecdab16af |
| 7 | Metrics and logs | AC 11 | Done | haiku | 4 tests, CellFieldBake* 182/182; DiscardPending gauge update not asserted (task 11 gap audit); commit 7c9581973 |
| 8 | Synthetic-grid builder in `Testing/`, goldens (Small, Standard, Large sized) and timing notes | AC 12, 14 | Done | sonnet | real World Generation preset goldens belong to the CoW consumer; SyntheticWorld.h in Testing/; 9 new tests (7 SLOW_), default filter 184/184, Golden 11/11, WorldGolden 9/9 (--all). Debug timing, serial/4 workers: Small 748/207 ms, Standard 1136/301, Large 1823/471. Tile size on Large serial: 64 2406, 128 1890, 256 1781, 512 1743 ms, so 256 default stands (ODQ 1). Large rebake 1 cell = 4 of 63 tiles; commit ee32fcb3e |
| 9 | `ITilePostPass` hook through `BakeWorld`, `BakedWorld`, `AffectedRect` and the resolution policy | RED-GREEN: AC 13 | Pending | sonnet | |
| 10 | `BakedWorld::RebakeAll` | RED-GREEN: AC 15 | Pending | sonnet | after tasks 5, 6 |
| 11 | Exhaustive test pass: gap audit + edge tests across tasks 1-10 | All `CellFieldBake*` green | Pending | sonnet | standing close-out rule; no mutation checks |
