**Spec:** @docs/specs/applications/dia/systems/diabgfx3d/instanced-sprites.md
**Status:** In Progress

Task order (dependency order, not spec numbering): 11, 1, 2, 3, 4, 5, 6, 8, 10, 12, 13, 14, 9, 7.

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 11 | Shared `InstanceBuffer` helper (static vertex buffer, transient `allocInstanceDataBuffer`, limits, draw counters) | RED-GREEN: AC 2, 3, 11 (CPU-side limits/counters) | Done | sonnet | 14 tests; 62 pass (2 shards); deps+arch clean. FINDING: bgfx instance stride must be a multiple of 16, so SpriteInstance padded to 48 B (spec RDQ 5); GPU paths compile-only |
| 1 | `SpriteInstance`, layouts, limits, static buffer (on `InstanceBuffer`) | RED-GREEN: AC 1, 2 | Done | sonnet | 7 tests; 21 pass (2 shards); deps+arch clean; SpriteInstance 48 B; count 0 clears and returns true; GPU upload compile-only |
| 2 | `SpriteAtlas` load + mip chain | RED-GREEN: AC 4, 12 | Done | sonnet | 14 tests; 21 pass (2 shards); deps+arch clean; stb_image reused (added bimg/3rdparty/stb include dir); UV origin top-left; LoadFromPng GPU path compile-only; first RED lost to build collisions (one real RED seen) |
| 3 | Shaders: billboard, palette decode, sway; cook entries | RED-GREEN: AC 5, 6, 7, 10 | Done | sonnet | 11 tests; 32 pass (2 shards); cooked dx11/dx12/vulkan; deps+arch clean. Shader text is cook-only (CPU reference SpriteMath tested); pixel check comes with task 4. Lane unpack uses floatBitsToUint; fallback if GPU fetch flushes denormals = uint16 vertex lane (renderer-side) |
| 4 | Renderer: cutout and translucent layers, depth state | RED-GREEN: AC 8, 9 | Done | sonnet | 8 SpriteDraw tests; 113 unit pass (2 shards); render_target3d E2E 14/14 on dx11 (AC 5,6,8,9,10 pixel-checked; AC 7 CPU reference only; dx12/vulkan not run; warn-once log not asserted). floatBitsToUint lane unpack works on dx11. Decal/cutout/particles/translucent views now routed to scene target. Pass-identity E2E tests now exclude the bottom status-bar rows (live frame counter) |
| 5 | Dynamic instances (transient buffer) | AC 3, 11 | Done | sonnet | 4 new SpriteDraw tests; 33 pass (2 shards, scoped); SubmitDynamic before Draw, Draw ends frame; <=2 draws/layer; GPU path compile-only |
| 6 | Gust texture binding | AC 10 | Done | sonnet | 4 SpriteInstanceGust tests; 24/shard pass; dx11/dx12/vulkan cooked; gust sampled at foot (x,z) (world up is y); no GPU pixel check |
| 8 | Palette table (`usePaletteTable`, `SetPaletteTable`) | AC 14, 15 | Done | sonnet | 7 new tests; 69 pass (2 shards, scoped); 3x256 linear table texture, max 256 entries; dx11/dx12/vulkan cooked; atlas already linear; GPU lookup cook-only (denormal-flush risk as task 3) |
| 10 | `SwayParams` split from `SpriteStyle`; no sway cost without it | AC 10, 16 re-run | Done | sonnet | 73 pass (2 shards, scoped); SwayParams optional on Draw, null = no sway cost (mode uniform + shader branch); sidecar deferred to task 9 (none existed); dx11/dx12/vulkan cooked; E2E not yet re-run |
| 12 | Draw into named pipeline layers (cutout, translucent, decal) from Feature F | AC 8, 9 | Done | sonnet | F Done; 7 new tests; 127 pass (2 shards, scoped); SpriteLayer::Decal (test, no write, blend; reuses translucent FS); MakeSpriteDrawViews from pipeline; decal routing already existed; CluicheTest edit not built yet |
| 13 | `groundAligned` flag (decal layer, depth bias in style) | AC 17 | Done | sonnet | AC 17; 131 unit pass (2 shards); render_target3d E2E 16/16 dx11 (also first GPU run of tasks 6/8/10/12 shaders: no regressions); circle 201px vs 200; bias 0 negative control hides far side; slope terrain is a stand-in cutout quad |
| 14 | `directColour` flag (tint, no palette/ink) | AC 18 | Done | sonnet | AC 18; 137 unit pass (2 shards); render_target3d E2E 17/17 dx11; flag in v_paletteSecondary.a; stage budget 600->800 frames for scene J |
| 9 | `SpriteStyle` sidecar and clamping | AC 16 | Pending | haiku |  |
| 7 | Metrics, profile, docs | AC 13 | Pending | haiku |  |
