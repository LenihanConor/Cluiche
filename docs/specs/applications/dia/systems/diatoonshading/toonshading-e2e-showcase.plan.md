**Spec:** @docs/specs/applications/dia/systems/diatoonshading/toonshading-e2e-showcase.md
**Status:** Done

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | HTML mockup `docs/mockups/toonshading-stage-mockup.html`: the height-field scene, toggles, tweak panel | User visual sign-off | Done | sonnet | Gate for the scaffold; record approval in the spec. Gate: user sign-off before task 2 |
| 2 | Scaffold stage `dia scaffold stage ToonShading`; empty field with foundation noise and time pin | AC 1 | Done | sonnet | Follow `RenderTarget3D` |
| 3 | Compose F1–F3 techniques: ramp, slope, hatch, ink, contours | AC 2 (those techniques), 8 | Done | sonnet | |
| 4 | Compose F4 techniques: palette, grade, grain | AC 2 (those techniques), 8 | Done | sonnet | F4 Done (2acf56d38), unblocked |
| 5 | Toggles and attribute panel bound to every parameter group | AC 3 | Done | sonnet | Generated from sidecars, no per-technique code |
| 6 | Deterministic capture mode (seed, pinned time) | AC 4 | Done | sonnet | |
| 7 | E2E scenario `toonshading`: golden compare and live-tweak check | AC 5, 6 | Done | sonnet | Golden generated once, then committed |
| 8 | Close-out: gap audit and edge tests | AC 7 | Done | sonnet | Exhaustive pass; no mutation checks |

**After Done (2026-12-10, user):** look tuned against the V-1 look-dev mockup and extended in the stage only (warp, water, form lines, tinted shadows, height palette, `stage.holdOpen`); `stage_root` load race fixed; golden re-recorded; AC 4/5 allow 0.2% of blocks over tolerance for edge-pixel flips. Commits bc07aaea3..3bf60159f. Flaky, not investigated: `test_grain_toggle` checkpoint timeout (once). Library candidates (shadow tint, warped noise, height palette) wait for a second consumer (V-1 3D map).
