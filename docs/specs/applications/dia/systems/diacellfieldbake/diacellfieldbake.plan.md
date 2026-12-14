**Spec:** @docs/specs/applications/dia/systems/diacellfieldbake/diacellfieldbake.md
**Status:** In Progress

System plan: tasks are the feature specs. Build order 1 → 3 (Feature 2 moved to DraoiHexWorldRelief).

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Feature 1: Fields and Classes ([plan](fields-and-classes.plan.md)) | Feature plan all Done; `CellFieldBake*` green | Done | sonnet | Feature 1 Done: all plan rows Done (parity sign-off pinned 3ac705026) |
| 3 | Feature 3: Parallel, Tiled and Incremental Bake ([spec](parallel-tiled-incremental.md)) | Own plan, written when Feature 1 is Done | Done | sonnet | Depends on Feature 1 `BakeRegion`; uses DiaParallelExecutor; Feature 3 Done: 11 plan rows, CellFieldBake* 241/241, goldens 11/11 + 9/9, Affected 8/8; Dia layer 15927/15932 with PerfPauseFixture excluded (stack overflow 0xC00000FD, unrelated) |
