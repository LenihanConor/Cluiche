**Spec:** @docs/specs/applications/dia/systems/diatoonshading/shadow-warp-value-palette.md
**Status:** In Progress

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Library: ShadowParams + sidecar + toonShadowTint, toonWarp, toonPaletteByValue, C++ references, reference tests, goldens | AC 1-6, 8 | Done | sonnet | 27 new tests, Toon* 252/252; 3 goldens recorded; cook dx11/dx12/vulkan clean (Debug) |
| 2 | Stage switch-over to the library functions and the shadow.* group | AC 7 | Done | sonnet | ToonShading* 33/33; E2E 7/7 against the unchanged golden |
