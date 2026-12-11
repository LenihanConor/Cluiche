**Spec:** @docs/specs/applications/dia/systems/diacellfieldbake/diacellfieldbake.md
**Status:** In Progress

System plan: tasks are the feature specs. Build order 1 → 3 (Feature 2 moved to DraoiHexWorldRelief).

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Feature 1: Fields and Classes ([plan](fields-and-classes.plan.md)) | Feature plan all Done; `CellFieldBake*` green | In Progress | sonnet | Tasks 1-12, 13a, 13b, 14 Done; AC 14 parity sign-off by user pending, then pin hash 0x8d09b8cc03bf17a6; spec stays Approved until then |
| 3 | Feature 3: Parallel, Tiled and Incremental Bake ([spec](parallel-tiled-incremental.md)) | Own plan, written when Feature 1 is Done | Pending | sonnet | Depends on Feature 1 `BakeRegion`; uses DiaParallelExecutor |
