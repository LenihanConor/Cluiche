**Spec:** @docs/specs/applications/dia/systems/diatoonshading/shader-library-foundation.md
**Status:** In Progress

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Module skeleton `Dia/DiaToonShading/`, module doc, deps, shader roots in `pipeline.toml` (library and `Testing/Shaders`), cook adds `source_roots` as `shaderc -i` paths | AC 1; `dia check deps`; DiaCLI pytest for the cook include change | Done | sonnet | AD-001 signed off 2026-11-23/24. Solo: touches DiaCLI + pipeline; pytest 8 pass; 9 shaders cook (dx11/dx12/vulkan) incl. out-of-root consumer; deps OK; MSBuild lib 0 warn. Cook also hashes .sh in source roots (over-invalidates). Not run: dia check sln-sync, shaderc stderr warnings |
| 2 | `noise.sh`, `colour.sh` with CPU references | RED-GREEN: AC 2, 3 (CPU reference tests; dx11 comparison needs harness, see task 4) | Done | sonnet | 33 tests pass (2 shards). RED: missing reference headers. Integer PCG hash cooks on dx11/dx12/vulkan, shaderc stderr empty. NoiseFixedPoints.h (Python double-precision expected values) ready for dx11 readback check in task 4/6. DiaToonShading.lib linked into DiaTests although tests are header-only |
| 3 | Parameter convention, sidecar, `ParamBinding` over an `AttributeSet` (live-tweakable), `Pack` | RED-GREEN: AC 4 | Pending | sonnet | Check whether `ParamBinding` already clamps with a warning; reuse if so |
| 4 | Golden harness in `Testing/` | AC 5 | Pending | sonnet | Unblocked: DiaBgfx3D Feature A Done 2026-12-05. Confirm headless GPU in GoogleTests vs CluicheTest stage (ODQ 1) |
| 5 | Observability (`TOON` log channel on cook/load failure) | AC 6 | Pending | haiku | |
| 6 | E2E: CluicheTest stage + E2E scenario for the golden harness and dx11 noise-vs-CPU check (AC 2, 5) | `dia scaffold stage ToonShading`; E2E scenario under `Cluiche/Tests/E2E/scenarios/cluichetest/` | Pending | sonnet | Planned at the end (user 2026-12-09). Start with the task 4 spike: if GoogleTests can create a headless bgfx device, fold the goldens in there and drop or shrink this row. Follow the `RenderTarget3D` stage pattern |
