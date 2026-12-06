**Spec:** @docs/specs/applications/dia/systems/diabgfx3d/render-targets-and-textures.md
**Status:** In Progress

Tests run in the Dia layer: `dia run googletest --layer dia --filter="..."` (or a CluicheTest stage if the spike says the test process cannot create a device). Full suite once, at Phase 4.

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Spike: depth-as-texture on bgfx D3D11, RGBA16F caps, can the test process create a device and read a target back. **Includes task 10** (MSAA decision: resolve before sampling, or no MSAA on the scene target) | Open Q1, Q2 and AC 12 answered in the notes below | Done | sonnet | Findings in Notes. Gates the rest. Unblocks DiaToonShading Feature 1 task 4. Spike: no pre-linked code |
| 2 | `RenderTarget` create/resize/destroy | RED-GREEN: AC 2, 10 | Done | sonnet | 11 tests, RED then GREEN, re-run by orchestrator: 11/11 over 2 shards. Fixture `Dia/DiaBgfx/Testing/BgfxTestDevice.h` (per-test init/shutdown, skips only if no device). Colour RGBA8/RGBA16F, depth D24S8 |
| 3 | `Canvas3D::SetSceneTarget` + view routing (views 0, 2, 3, optionally 8; never 4-7) | RED-GREEN: AC 1, 3, 4 | Done | sonnet | 9 tests; DiaBgfx* regression 46/46 re-run by orchestrator. `SceneTargetRouting` helper (injectable setter) routes views 0,2,3 and CellField view 8 every frame from `Canvas3D::StartFrame`; null target = invalid handle. Tests use clear-only draws (cooked shaders not reachable from the test cwd); AC 4 via setter-call assertions + stand-in target, real-window check is task 13. Test helper `Dia/DiaBgfx/Testing/BgfxTestReadback.h`. Routing is by hard-coded view ids until Feature F exists |
| 4 | Depth sampling test pass | RED-GREEN: AC 5 | Pending | sonnet | Fallback if spike says depth sampling fails: second colour attachment with linear depth |
| 5 | `BgfxTextureHandle::CreateDynamic` / `Update` (RGBA8, RGBA16F, R32F) | RED-GREEN: AC 6, 7 | Pending | sonnet | |
| 6 | Readback: async ticket, `ReadColourBlocking`, capture integration | RED-GREEN: AC 8, 12, 13 | Pending | sonnet | |
| 7 | Capability failure paths, `BGFX` logs, metrics `bgfx.rt_bytes` and `bgfx.dyn_tex_updates_per_frame` | AC 9, 11 | Pending | haiku | |
| 8 | Module docs (`dia.bgfx...module.md`, `dia.bgfx3d...module.md`) | `dia check deps` | Pending | haiku | |
| 9 | Migrate duplicates: `ShadowRenderer` depth target onto `RenderTarget`; `CellFieldRenderer` R32F grids and `UIOverlayRenderer` texture updates onto `CreateDynamic`/`Update` | Existing shadow, CellField and UI golden tests unchanged | Pending | sonnet | Amended 2026-11-24, re-sign-off pending: confirm with user before starting this task. If a migration is not clean, record why here |
| 10 | (folded into task 1) | | Done | sonnet | MSAA: scene target renders without MSAA, no resolve |
| 11 | Gap audit and edge tests across AC 1-13 (bounds, zero/oversize, repeated Destroy, Resize while target set, format round-trips) | Scoped Dia filter. No mutation checks, no sanitizer | Pending | sonnet | Explicit close-out task per standing practice |
| 12 | Release link for bgfx tests: `DiaTests.vcxproj` Release gets `DiaBgfx.lib`, `DiaValueSchema.lib`, `bgfx.lib`, `bimgRelease.lib`, `bxRelease.lib`, the `External/bgfx/lib/Release/` lib dir; bgfx/bx/bimg include dirs added to Debug and Release (user request 2026-12-05) | Debug build + scoped run in task 2; Release build once at close-out (Phase 4) | Done (Debug) | haiku | Debug build+link verified via task 2 run; Release build still due at close-out. Edited by orchestrator; files already `ExcludedFromBuild` in Release stay excluded unless a bgfx test is meant to run there |
| 13 | CluicheTest stage `RenderTarget3D` (via `dia scaffold stage`): real Canvas3D frame loop renders a mesh into a scene target, draws it to the backbuffer with UI on top, resizes the window, captures and compares to a golden | E2E run via `dia`; covers AC 3, 4, 8, 10 in a real window (user chose option 1, 2026-12-05) | Pending | sonnet | Runs after tasks 3-7. Reusable by Feature D and DiaToonShading. Needs a UI draw (views 4-7) on top of the scene |

## Notes

**Spike (task 1, 2026-12-05, NVIDIA real D3D11):**
- **Q1 depth sampling: works.** D24S8, D32F and D16 depth textures with `BGFX_TEXTURE_RT | BGFX_SAMPLER_UVW_CLAMP | BGFX_SAMPLER_POINT` sample in a following draw (`.r`), same bgfx frame. Use D24S8 (matches ShadowRenderer) or D32F. Never `BGFX_TEXTURE_RT_WRITE_ONLY`. Linear-depth fallback not needed.
- **Caps checks:** `getCaps()->formats[fmt] & BGFX_CAPS_FORMAT_TEXTURE_FRAMEBUFFER` (plus `_TEXTURE_2D` to sample); tests need `supported & BGFX_CAPS_TEXTURE_READ_BACK` and `_TEXTURE_BLIT`. RGBA16F and R32F both OK as render targets here. Do not call `getCaps()` before `bgfx::init`.
- **AC 12 headless: yes.** `bgfx::init` with null `nwh` fails; a never-shown Win32 window HWND works. Call `bgfx::renderFrame()` before init (single-threaded), `BGFX_RESET_NONE`. No existing Dia test creates a device; a new fixture is needed (hidden HWND, init, reverse-order teardown; destroy all bgfx objects before `bgfx::shutdown()`). Skip, not fail, if init fails. Untested: no-GPU/WARP/CI machines.
- **Readback:** `Canvas::RequestFrameCapture` (`requestScreenShot`) needs a swapchain and cannot read an offscreen target. Use `bgfx::blit` into a `BGFX_TEXTURE_BLIT_DST | BGFX_TEXTURE_READ_BACK` texture, `readTexture`, then `frame()` until the returned frame number. Clear values are packed 8-bit, so exact RGBA16F/R32F checks need a draw.
- **Q2 MSAA (task 10):** backbuffer has no MSAA today (`BGFX_RESET_VSYNC` only). Scene target is created without MSAA and sampled directly; no resolve. Applies to D's Open Q3 too.
- **Test location:** `Dia/Tests/DiaTests/DiaBgfx3D/` and `.../DiaBgfx/`; copy `TestMeshRenderer.cpp` pattern; add `ClCompile` rows via `dia docs vcxproj-add`. Fixture belongs in `Dia/DiaBgfx/Testing/`.
- **Build gotchas:** `DiaTests.vcxproj` Debug links bgfx/bimg/bx libs, Release does not (bgfx tests will not link in Release). No bgfx include dirs in the test project; add them. Cooked shaders live in `Cluiche/bin/CluicheTest/Debug/x64/assets/shaders/dx11/`; the fixture needs that path.
- Probe code deleted, nothing left behind.
