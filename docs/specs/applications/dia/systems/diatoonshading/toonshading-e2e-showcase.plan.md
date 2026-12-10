**Spec:** @docs/specs/applications/dia/systems/diatoonshading/toonshading-e2e-showcase.md
**Status:** In Progress

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | HTML mockup `docs/mockups/toonshading-stage-mockup.html`: the height-field scene, toggles, tweak panel | User visual sign-off | Pending | sonnet | Gate for the scaffold; record approval in the spec. Gate: user sign-off before task 2 |
| 2 | Scaffold stage `dia scaffold stage ToonShading`; empty field with foundation noise and time pin | AC 1 | Pending | sonnet | Follow `RenderTarget3D` |
| 3 | Compose F1–F3 techniques: ramp, slope, hatch, ink, contours | AC 2 (those techniques), 8 | Pending | sonnet | |
| 4 | Compose F4 techniques: palette, grade, grain | AC 2 (those techniques), 8 | Pending | sonnet | F4 Done (2acf56d38), unblocked |
| 5 | Toggles and attribute panel bound to every parameter group | AC 3 | Pending | sonnet | Generated from sidecars, no per-technique code |
| 6 | Deterministic capture mode (seed, pinned time) | AC 4 | Pending | sonnet | |
| 7 | E2E scenario `toonshading`: golden compare and live-tweak check | AC 5, 6 | Pending | sonnet | Golden generated once, then committed |
| 8 | Close-out: gap audit and edge tests | AC 7 | Pending | sonnet | Exhaustive pass; no mutation checks |
