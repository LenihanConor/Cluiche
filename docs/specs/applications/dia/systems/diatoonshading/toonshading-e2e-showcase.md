# Feature Spec: DiaToonShading E2E Showcase

## Parent System
@docs/specs/applications/dia/systems/diatoonshading/diatoonshading.md

**Gameplay Domains:** rendering
**Depends on:** Shader Library Foundation (F1), Ink and Lines (F2), Light and Hatch (F3), Colour and Surface (F4)
**Research:** docs/research/tile_renderin_art_pipeline/summary.md

## Status
`Done` (2026-12-10, user; acceptance criteria and open questions accepted as drafted). Drafted 2026-12-10. Moved here from Feature 1 task 6 (user 2026-12-09). Specced before Colour and Surface is built (user 2026-12-10): the spec uses F4's approved API, and every task that needs a F4 shader stays Blocked until F4 is Done.

## Summary

A `ToonShading` CluicheTest stage that shows every DiaToonShading technique on **one animated procedural height field**, plus an E2E scenario that captures it. The field is shaded like terrain from the library's includes only: toon ramp and slope, coverage hatching, iso-line ink and contours, palette bands, saturation grade and paper grain. Every look parameter is a live attribute, so a panel (and the Inspector, DiaAPI and parameter files) can change it while the stage runs. The stage is the one place where the whole look can be seen and tweaked together, and its golden is the system's end-to-end check.

## Goals

1. **Stage.** `ToonShading` appears in the stage list, scaffolded with `dia scaffold stage ToonShading`, following the `RenderTarget3D` stage pattern.
2. **One scene, every technique.** A height field built from the Foundation noise (animated by a time input), shaded by a single fragment shader composed from the includes in F1–F4. Nothing in the shader is specific to terrain except the scene it samples.
3. **Per-technique toggles.** Each technique (ramp, hatch, ink, contours, palette, grade, grain) has an on/off attribute, so a single technique can be seen alone.
4. **Live tweaking.** Every parameter group (`SampleParams`, `LightParams`, `HatchParams`, `InkParams`, `LineParams`, `BoilParams` and the F4 groups) is bound through its `AttributeSet`, shown in a panel, and applied the next frame.
5. **Deterministic capture.** A fixed seed and a fixed simulated time (no wall clock) make the frame golden-stable.
6. **E2E scenario.** Under `Cluiche/Tests/E2E/scenarios/cluichetest/toonshading/`: launch the stage, capture the frame, compare with a golden; change one attribute live and capture again.

## Non-Goals

- New shader techniques. This feature composes what F1–F4 ship.
- Terrain, hex or world vocabulary. The scene is a procedural height field; it is not a map (TOON-001).
- Sprite and mesh ink (system spec ODQ 1).
- A reusable material. The composed fragment shader lives in the stage, not in the library (system Non-Responsibilities: no materials).
- Per-technique goldens. Those are in each feature's own tests.

## Design

- **Stage and modules.** The stage follows `RenderTarget3DTestStageModule` and `RenderTarget3DRenderModule`: a stage module owning the lifecycle and a render module that draws the field full-screen with the composed shader. Game and render logic run where `RenderTarget3D` runs them (SimPU for logic per project rule; the render module on the render PU). Parameter changes cross PU boundaries as streams, never mutex-guarded reads.
- **Scene.** A full-screen quad. The fragment shader samples the foundation fbm and ridged noise to form a height, derives a gradient, then feeds `toonNormalFromGradient`, `toonRamp`, `toonSlope`, `toonHatch` (coverage from the ramp, slope raises it), iso-line ink and contours on the height, palette slots by noise band, grade and grain last.
- **Time.** The height field animates slowly through a `u_time`-style noise offset. The capture mode pins time to a fixed value and seed, so no frame depends on frame rate.
- **Panel.** A debug panel generated from the attribute sets and their schema sidecars (ranges, defaults); no per-technique panel code (TOON-006).
- **Capture.** Reuse the `RenderTarget3D` capture path and its golden in `Cluiche/Assets/CluicheTest/captures/reference/`.

## Acceptance Criteria

1. **Stage exists.** `dia run cluichetest` lists and launches `ToonShading`; the stage enters its run phase with no shader load, cook or log errors.
2. **Every technique visible.** With all toggles on, each technique's contribution is measurable on the captured frame (for example: hatch strokes present on steep or dark areas, ink on iso-lines, more than one palette colour, grain variance above zero). With a technique's toggle off, that contribution is absent.
3. **Live tweak.** Changing one attribute (for example `bandCount`, hatch coverage or an ink width) through the panel or DiaAPI changes the next captured frame; restoring it returns the original frame exactly.
4. **Deterministic.** Two captures with the same seed and pinned time are identical (1/255 tolerance on a 3×3 mean, with up to 0.2% of blocks allowed over it: single pixels on a hard band or hatch edge can flip run to run).
5. **Golden.** The E2E scenario compares the default capture with a stored golden at the Foundation harness tolerance (1/255 on a 3×3 mean), allowing up to 0.2% of blocks over it as in AC 4.
6. **Param-change check.** The scenario applies one live attribute change, captures again, and asserts the frame differs from the golden by more than the tolerance.
7. **No library change.** No file under `Dia/DiaToonShading/Shaders/` or any `*Params.h` changes in this feature; if one needs to, stop and raise it.
8. **Cooks.** The composed stage shader cooks for dx11, dx12 and vulkan with no warnings.

## Binding Decisions

| ID | Decision | How this feature complies |
|---|---|---|
| TOON-001 | No world vocabulary | The scene is a procedural height field; names are techniques, not terrain |
| TOON-003 | Includes plus parameter groups, no runtime shader generation | The stage shader is composed from the includes and cooked offline |
| TOON-006 | Every parameter live-tweakable, no hard-coded look values | The panel binds every attribute set; the stage shader has no look literals |
| Project rule | Mockup before any visual or editor feature | Task 1 is an HTML mockup the user signs off before the scaffold |
| Project rule | PU boundaries are streams | Panel-to-render parameter updates use streams, no mutex-guarded cross-PU reads |

## Open Design Questions

1. **One fused shader versus per-technique passes.** One fragment shader is simplest and matches the prototype, but ties the stage to every include compiling together. System ODQ 2 says measure cost where it matters; this stage is a showcase, so the default is one shader, and a per-technique pass split is out of scope.
2. **Stage-owned fragment shader and the "no materials" rule.** The composed shader lives under the test stage's own shader root, not `Dia/DiaToonShading/Shaders`. Confirm that the CluicheTest shader root can include `<toon/...>` (the cook's `source_roots` include paths from F1 task 1 should allow it).
3. **Golden stability across machines.** The captured frame depends on the GPU's noise and derivative behaviour (`fwidth`); the F1 goldens already pass headless on this machine. The scenario golden may need a looser tolerance on other hardware; decide when a second machine runs it. *Amended 2026-12-10 (user):* even on this machine about one run in three flips a few dozen edge pixels (up to ~0.1% of blocks once form lines and coast ink were added), so AC 4 and 5 allow 0.2% of blocks over the tolerance; a real look change moves more than 5%. Cross-machine stability is still open.

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | HTML mockup `docs/mockups/toonshading-stage-mockup.html`: the height-field scene, toggles, tweak panel | User visual sign-off | Not Started | sonnet | Gate for the scaffold; record approval in this spec |
| 2 | Scaffold stage `dia scaffold stage ToonShading`; empty field with foundation noise and time pin | AC 1 | Not Started | sonnet | Follow `RenderTarget3D` |
| 3 | Compose F1–F3 techniques: ramp, slope, hatch, ink, contours | AC 2 (those techniques), 8 | Not Started | sonnet | |
| 4 | Compose F4 techniques: palette, grade, grain | AC 2 (those techniques), 8 | Blocked | sonnet | Needs Colour and Surface Done |
| 5 | Toggles and attribute panel bound to every parameter group | AC 3 | Not Started | sonnet | Generated from sidecars, no per-technique code |
| 6 | Deterministic capture mode (seed, pinned time) | AC 4 | Not Started | sonnet | |
| 7 | E2E scenario `toonshading`: golden compare and live-tweak check | AC 5, 6 | Not Started | sonnet | Golden generated once, then committed |
| 8 | Close-out: gap audit and edge tests | AC 7 | Not Started | sonnet | Exhaustive pass; no mutation checks |
