# Research Summary — Split GoogleTests into Per-Layer Test Exes

**Session folder:** docs/research/googletest_split/
**Date:** 2026-11-25
**Predecessor:** [google_test_suite_speed/summary.md](../google_test_suite_speed/summary.md) (2026-06-06: SLOW_ tags, Release full suite, sharding, narrow PCH; restructuring was deferred then)

## One-Line Answer

Replace the single `GoogleTests.exe` with five test exes split along the Dia → Draoi → Application layers. Keep `googletest` as the umbrella target so existing workflow text still works, and add a scoped target per exe.

## Problem

Compile time, not run time (sharding and filtering cover run time). A second goal is letting two agents build and test different layers at once.

Measured 2026-11-25:

| | |
|---|---|
| Test sources | 1,123 .cpp, ~400k lines, one exe |
| Linked | 104 ProjectReferences, ~100 libs, plus 51 app sources (CoW 33, CluicheTest 9, CluicheEditor 3, others) compiled straight in |
| Output | 211 MB exe, 3.1 GB .pdb, 947 MB .ilk, 3 GB intermediates |
| Largest folders (lines) | CoW 58k, DiaCellLayers 27k, DiaCellHistory 20k, Core 19k, DiaValueSchema 17k, Draoi 15k, DiaObservation 12k, DiaDeferredStep 12k, ApplicationFlow 12k |
| Incremental link | ~6 s in the last build (last .obj → exe). Compile is the main cost, mostly fan-out when a Dia header changes |
| PCH | `gtest.h` only. Common headers: `StringCRC.h` 333 files, `<string>` 327, `<vector>` 261, `json.h` 216, `<cmath>` 160, `<memory>` 135, `Vector2D.h` 118, `DynamicArrayC.h` 112 |

## Ruled Out

- **Raising MSBuild `/m:2`** (`compile_code_stage.py:292`). The user tried it and it stalled the machine. Every project already compiles with /MP across 64 cores. Keep `/m:2`.
- **One exe per module** (100+ exes). Too much project and link overhead.

## Chosen Shape

| Exe | Contents | Links |
|---|---|---|
| `DiaCoreTests` | Core, Maths, Containers, Geometry, Streams | a handful of libs |
| `DiaTests` | the rest of Dia (systems, VisualDebuggers, Editor, DebugServer) | Dia only |
| `DraoiTests` | Draoi | Dia + Draoi |
| `CoWTests` | CoW (owns the CoW sources compiled in today) | as CoW needs |
| `CluicheTests` | CluicheTest, CluicheEditor, CluicheGameBaseline, Integration | as needed |

A shared `GoogleTestsMain` static lib holds `Main.cpp`, pch, `Fixtures/` and the `DIA_*_DEATH` macros. `dia check arch` can enforce that each test exe only depends on its own layer and those below it.

What this buys:

- A CoW test edit no longer recompiles or relinks the Dia tests.
- Each exe links fewer libs.
- Separate output and intermediate folders, so two agents can build and run different test exes without exe/pdb lock fights.

**Limit:** Dia/Draoi libs all build into one `sharedlibs` folder, so two agents rebuilding the same lib still collide. Full isolation needs the DiaCLI worktree support, which is a separate problem (builds always hit the main repo).

## Impact Survey — What Breaks

Keeping `googletest` as an umbrella target (build and run all five) keeps the ~25 skill/command files, docs and memories that say `dia run googletest` working.

| Area | Change needed |
|---|---|
| `pipeline.toml` | One `[targets.googletest]` (also `default_target`). Needs five targets + umbrella. Split the deploy list per exe; today every manifest and stage asset is copied for all tests |
| `commands/test/googletest_runner.py` | Hardcoded exe path, `out/GoogleTests/last_run.xml` and error hints. Loop over exes and merge results |
| `commands/test/shard_runner.py` | Single `out/GoogleTests/` folder. Give each exe its own folder so parallel agents don't overwrite each other |
| `--filter` semantics | With the umbrella, a filter builds all five exes, which loses the saving. An exe with zero matches must not count as a failure |
| `cli/launch.py`, `cli/run.py`, `cli/test.py` | `target == "googletest"` special cases become "is a test target" (sharding, filter, SLOW_ handling) |
| `cli/check.py:344-362` (`dia check sanitizer`) | Hardcoded build and `GoogleTests.exe` path. Run all five under ASan/UBSan |
| `cli/check.py:823` (`dia check spec-sync`) | `googletests` source-dir entry. One per suite |
| `commands/docs/test_scaffold_cmd.py` | Writes to `Tests/GoogleTests/<Module>`. Pick the exe from the header's layer, and update the printed hint |
| `dia docs vcxproj-add GoogleTests ...` | Plans and skills must name the right project |
| `Tests/E2E/plugin.py:332`, `cli/diagnose.py:20` | Map target → `GoogleTests` process name. Add the five |
| `Dia/DiaPipelineEditor/PipelineBuildManager.cpp:100` | Defaults to `googletest`. Fine with the umbrella |
| `agent/config.py`, `handoff.py`, `loop.py`, `tools.py` | Text mentions only. Fine with the umbrella |
| `Cluiche.sln` | Five projects + shared lib; `dia check sln-sync` files them under Tests |
| `.cppcheck-suppressions.xml` | `*/GoogleTests/*` patterns. Change to `*/Tests/*` or the new paths |

### Migration hazards

- **13 cross-folder `#include "../..."` test helpers:** `../DiaValueSchema/ValueSchemaTestSupport.h` (3), `RampTestSupport.h` (1), `../DiaGraphics/HexTopologyToCellGridDesc.h` (5), `../WorldStep/WorldStepTestRig.h` (2), `WorldStepSaveRig.h` (2). If a helper ends up in a different exe from its users, it moves to that module's `Testing/` folder or the shared lib.
- **11 files with hardcoded repo paths:** e.g. `Cluiche/Tests/GoogleTests/CoW/Golden/*.json`, `CoW/Fixtures/biomes_extra.json`, `Draoi/Golden/weather_pipeline.golden.json`. These break if folders move.
- **51 app sources compiled into the tests:** split them by owner exe.
- **Uncommitted CoW weather work** (2026-11-25) touches `GoogleTests.vcxproj`. Land it before the split starts.

### Docs and workflow text

These mention GoogleTests: `CLAUDE.md`, `.claude/skills/{gtest,build,verify,tdd,dispatch,implement,cow-mode,refactor-*,research-*}.md`, `.claude/commands/{gen-tests,implement,refactor,research}.md`, `.claude/steering/{commands,logs,structure,tech}.md`, `docs/reference/tools/diacli.md`, `docs/reference/testing/writing-tests-guide.md`. With the umbrella, most only need a line about using the scoped target while iterating.

## Open Design Questions

1. **How does `--filter` pick an exe?** Either you name the scoped target yourself (simple; you need to know where a suite lives), or the CLI keeps a suite-to-exe index built from each exe's test list and builds only the matching exes. Recommendation: name the target first, add the index later.
2. **Full suite.** Stays Release (`full_suite_config`). The umbrella builds and shards each exe one after another, because of `/m:2`.
3. **PCH.** Widen it per exe with stable standard library and Core headers? The 2026-06 research warned to keep it narrow. Measure per exe after the split.

## Next Step

Measure a baseline once the tree is quiet (clean build, one test .cpp touched, one popular Dia header touched; MSBuild performance summary). Then `/spec-system` or `/refactor`. About 5 vcxproj files, re-homing 1,123 files, ~10 DiaCLI files, plus the helper and path fixes.
