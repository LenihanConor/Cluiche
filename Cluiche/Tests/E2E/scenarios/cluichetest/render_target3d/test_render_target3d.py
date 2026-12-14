"""DiaBgfx3D Feature A (render targets), Task 13: RenderTarget3DTestStage in a real window.

The render-thread half of the stage (RenderTarget3DRenderModule) creates a scene RenderTarget, hands it
to Canvas3D, reads it back asynchronously, resizes the canvas 10 times and requests three backbuffer
captures; the sim half draws a lit cube plus a magenta debug 2D rectangle ("UI") over its centre.
This scenario checks the backbuffer captures pixel-wise against the target read-back values the stage
wrote to RenderTarget3D_probes.json:

  AC3   present off: the backbuffer shows nothing of the scene, the target still holds the mesh
  AC4   UI (view 5) is drawn onto the backbuffer on top of the presented scene, with and without present
  AC8   the final backbuffer is captured with the target in use (present on == target colours)
  AC10  render-side: ten resizes tracked, ByteSize stable (checked in the stage; result in the probes file)
  Feature F, one post/composite pass on the GPU path (RT3D_pass_* captures, taken after the resize checks):
    pass_on    exposure 1.0 pass enabled == no-pass baseline (identity)
    pass_half  SetPassParams exposure 0.5 -> clearly darker than the baseline (exposure reaches the shader)
    pass_off   SetPassEnabled(false) -> equal to the baseline again
  Feature B, Instanced Sprites on the GPU path (RT3D_spr_* captures, after the pass phases; procedural palette-mask
  atlas, cutout + translucent layers drawn by SpriteInstanceRenderer::Draw into the scene target):
    AC8   cutout vs mesh depth: hidden behind the cube, hides what is behind it, texels below cutoff show what is behind
    AC5/6 mask regions render primary/secondary/accent/ink within 2/255; two palettes give the same silhouette
    AC9   translucent alpha 0.5 = mean with what is behind, writes no depth (a farther cutout drawn after is not hidden)
    AC10  rigid instance identical between two times, flexible one moves
    AC17  groundAligned decals, top-down camera: circle cell of diameter `scale`, quarter-turned square (phaseSeed),
          not hidden on a 4 degree slope at the default bias (scene H) while bias 0 hides the far side (scene I)
    AC18  directColour: painted cell renders texel colours unchanged with white tint (cutout and translucent),
          multiplied by the tint otherwise, black stays black; a masked instance of another cell in the same
          layer still decodes (scene J, two draws: one per layer)
    (AC7 tilt/upright stays covered by the CPU reference only.)
  Feature E, Heightfield Mesh (RT3D_hf capture, after the sprite scenes; procedural R32F height texture, 3 x 3 chunks with a
  partial row, default flat-lit material, tilted camera):
    AC4/8 no clear-colour pixel at any probe point inside the field (no holes); chunk borders show no cracks (no clear
          pixel on or beside a border) and the colour step across a border is no larger than across a mid-chunk line
    AC5   horizon camera 70 degrees from vertical, skirt on: no clear-colour pixel below the skirt's far edge; the same
          view with the skirt off shows clear pixels there (negative control, so the check can fail)
  Feature G, Instanced Meshes on the GPU path (after the post stack scenes; the cube mesh drawn by InstancedMeshRenderer::Draw into the
  scene target with the lighting Canvas3D built for the frame, compared with the normal MeshRenderer draw of the sim half):
    AC2   1200 instances of one mesh are one draw call; the bgfx.mesh_instances_drawn / bgfx.mesh_instance_draws gauges (AC8) carry it
    AC3   an instance renders at its position, scale and yaw: silhouette box vs the projected corners; same pixels as the normal draw
    AC4   tint multiplies the material colour; a variant in range recolours (table x tint); an out-of-range variant draws like variant 0
    AC5   lit pixels of an instance match the normal draw of the same transform and light within 2/255 (two transforms)
    AC7   bound to opaque it depth-tests against the cube (hidden behind it, visible in front); an unknown layer draws nothing
  golden  centre crop of the present-on capture vs Cluiche/Assets/CluicheTest/captures/reference/RenderTarget3D_golden.png
          (record with `dia capture bless RenderTarget3D_golden` after viewing the run capture)
"""
import json
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "cellfield_render"))
import cf_png  # noqa: E402

_STAGE = "RenderTarget3DTestStage"
_CHECKPOINT = "test.render_target3d.passed"
_TAGS = ("RT3D_present_on", "RT3D_present_off", "RT3D_after_resize",
         "RT3D_pass_base", "RT3D_pass_on", "RT3D_pass_half", "RT3D_pass_off", "RT3D_ambient_ref",
         "RT3D_spr_a", "RT3D_spr_b1", "RT3D_spr_b2", "RT3D_spr_c", "RT3D_spr_d", "RT3D_spr_e1", "RT3D_spr_e2",
         "RT3D_spr_g", "RT3D_spr_h", "RT3D_spr_i", "RT3D_spr_j", "RT3D_hf", "RT3D_hf_horizon", "RT3D_hf_horizon_off", "RT3D_ps_off")
_GOLDEN_TAG = "RenderTarget3D_golden"
_CROP = (400, 300)
_MAGENTA = (255, 0, 255)

_state = {"ran": False, "images": {}, "probes": None}


def _dirs(request):
    root = Path(request.config._dia_repo_root)
    run = root / "Cluiche" / "out" / "CluicheTest" / "captures" / "run"
    ref = root / "Cluiche" / "Assets" / "CluicheTest" / "captures" / "reference"
    return run, ref


def _ensure_run(dia_client, request):
    if _state["ran"]:
        return
    run_dir, _ = _dirs(request)
    for stale in list(run_dir.glob("RT3D_*")) + list(run_dir.glob("RenderTarget3D_probes.json")):
        stale.unlink()

    dia_client.send_command("dia.automation.navigate_to", {"target": _STAGE})
    try:
        result = dia_client.poll_checkpoint(_CHECKPOINT, timeout_s=90.0)
        assert result.get("passed"), f"Stage did not pass: {result}"
        deadline = time.time() + 40.0
        while time.time() < deadline and not all((run_dir / f"{t}.png").exists() for t in _TAGS):
            time.sleep(0.5)
        time.sleep(0.5)  # let the last PNG finish writing
    finally:
        dia_client.abort_stage()
        dia_client.send_command("dia.automation.navigate_to", {"target": "Boot"})
    probes = run_dir / "RenderTarget3D_probes.json"
    assert probes.exists(), f"probes file missing: {probes}"
    _state["probes"] = json.loads(probes.read_text())
    _state["ran"] = True


def _img(request, tag):
    if tag not in _state["images"]:
        run_dir, _ = _dirs(request)
        path = run_dir / f"{tag}.png"
        assert path.exists(), f"capture missing: {path}"
        _state["images"][tag] = cf_png.read_png(path)
    return _state["images"][tag]


def _px(img, xy):
    x, y = xy
    row = img.rows[y]
    return tuple(row[x * 4:x * 4 + 3])


def _close(a, b, tol):
    return all(abs(int(p) - int(q)) <= tol for p, q in zip(a, b))


def _setup(dia_client, request):
    _ensure_run(dia_client, request)
    return _state["probes"]


def test_render_side_checks_pass(dia_client, request):
    """AC3 (redirect, target keeps mesh with present off), AC10 (ten tracked resizes, stable ByteSize)."""
    p = _setup(dia_client, request)
    assert p["redirect_ok"], p
    assert p["no_present_ok"], p
    assert p["resize_ok"], p
    assert p["bytes_ok"], p
    assert p["after_ok"], p
    assert p["resizes"] == 10, p
    # The target readback must be a real image: mesh colour differs from the clear colour.
    assert not _close(p["target_mesh"], p["target_clear"], 12), p


def test_present_on_backbuffer_shows_scene_with_ui_on_top(dia_client, request):
    """AC8 + AC4 + present: backbuffer pixels equal the target read-back; UI covers the mesh centre."""
    p = _setup(dia_client, request)
    img = _img(request, "RT3D_present_on")
    assert (img.width, img.height) == (p["width"], p["height"]), (img.width, img.height, p)
    assert _close(_px(img, p["mesh_probe"]), p["target_mesh"], 4), (_px(img, p["mesh_probe"]), p["target_mesh"])
    assert _close(_px(img, p["clear_probe"]), p["target_clear"], 4), (_px(img, p["clear_probe"]), p["target_clear"])
    # View ordering: the debug 2D rectangle (view 5) is on top of the presented scene at the cube centre.
    assert _close(_px(img, p["centre"]), _MAGENTA, 4), _px(img, p["centre"])


def test_present_off_backbuffer_has_no_scene_but_ui(dia_client, request):
    """AC3: present off -> nothing of the scene on the backbuffer; AC4: UI still drawn there."""
    p = _setup(dia_client, request)
    img = _img(request, "RT3D_present_off")
    mesh_px = _px(img, p["mesh_probe"])
    # With present off the stage draws the scene with an alternate look, so the target holds a different
    # colour than before. The backbuffer keeps stale pixels (nothing clears or draws it), but it must not
    # show the CURRENT scene: a leak of the scene views would put the alternate colour on the backbuffer.
    assert not _close(p["target_mesh_present_off"], p["target_mesh"], 12), p
    assert not _close(mesh_px, p["target_mesh_present_off"], 12), f"current scene leaked to the backbuffer: {mesh_px}"
    assert _close(_px(img, p["centre"]), _MAGENTA, 4), f"UI missing with present off: {_px(img, p['centre'])}"


def test_after_resizes_final_backbuffer_matches(dia_client, request):
    """AC8/AC10: after 10 resizes and back to the start size the final backbuffer still shows scene + UI."""
    p = _setup(dia_client, request)
    img = _img(request, "RT3D_after_resize")
    assert (img.width, img.height) == (p["width"], p["height"]), (img.width, img.height, p)
    assert _close(_px(img, p["mesh_probe"]), p["target_mesh_after"], 4)
    assert _close(_px(img, p["mesh_probe"]), p["target_mesh"], 4)
    assert _close(_px(img, p["clear_probe"]), p["target_clear"], 4)
    assert _close(_px(img, p["centre"]), _MAGENTA, 4)


def test_present_on_matches_golden(dia_client, request):
    """Golden: centre crop of the present-on capture (per-channel tolerance 2)."""
    _setup(dia_client, request)
    _, ref_dir = _dirs(request)
    golden_path = ref_dir / f"{_GOLDEN_TAG}.png"
    assert golden_path.exists(), f"golden missing: {golden_path} (bless it after viewing the run capture)"
    golden = cf_png.read_png(golden_path)
    run = _img(request, "RT3D_present_on")
    assert (run.width, run.height) == (golden.width, golden.height)
    worst, count = cf_png.max_channel_delta(cf_png.crop_centre(run, *_CROP), cf_png.crop_centre(golden, *_CROP))
    assert worst <= 2, f"golden mismatch: max channel delta {worst} on {count} channels"


_STATUS_BAR_ROWS = 40  # rows at the bottom holding the live status text


def test_cube_face_is_not_self_shadowed(dia_client, request):
    """A lone convex cube cannot shadow itself: with the directional light on, its face reads clearly brighter than the
    ambient-only render of the same pixel. Before the shadow-depth fix (light matrix clip depth -1..1 on a 0..1 backend,
    no texture-origin flip) the whole face sat in shadow and read almost ambient-only (lit contribution about 10 per channel instead of 33)."""
    _setup(dia_client, request)
    lit, ambient = _img(request, "RT3D_pass_base"), _img(request, "RT3D_ambient_ref")
    w, h = len(lit.rows[0]) // 4, len(lit.rows)
    probe = (w // 2 + 100, h // 2)                                  # on the cube face, clear of the UI rectangle
    lit_px, amb_px = _px(lit, probe), _px(ambient, probe)
    assert sum(lit_px) - sum(amb_px) >= 3 * 25, (lit_px, amb_px)    # shadowed: about 29 summed; lit: about 95


def _full_delta(a, b):
    assert (a.width, a.height) == (b.width, b.height)
    # The bottom status bar carries a live frame counter ("N / 600") that changes between captures,
    # so it is excluded; the scene, UI rectangle and background are still compared in full.
    keep = a.height - _STATUS_BAR_ROWS
    return cf_png.max_channel_delta(a.rows[:keep], b.rows[:keep])


def _mean_rgb(img, crop):
    rows = cf_png.crop_centre(img, *crop)
    total = n = 0
    for r in rows:
        for i in range(0, len(r), 4):
            total += r[i] + r[i + 1] + r[i + 2]
            n += 3
    return total / n


def test_post_pass_exposure_one_is_identity(dia_client, request):
    """One enabled post/composite pass at exposure 1.0 renders the same frame as no pass."""
    p = _setup(dia_client, request)
    assert p["pass_ok"], p
    worst, count = _full_delta(_img(request, "RT3D_pass_on"), _img(request, "RT3D_pass_base"))
    assert worst <= 2, f"pass at exposure 1.0 is not identity: max channel delta {worst} on {count} channels"


def test_post_pass_exposure_reaches_shader(dia_client, request):
    """Exposure 0.5 via SetPassParams: the frame is much darker than the no-pass baseline."""
    _setup(dia_client, request)
    base = _mean_rgb(_img(request, "RT3D_pass_base"), _CROP)
    half = _mean_rgb(_img(request, "RT3D_pass_half"), _CROP)
    ratio = half / base
    assert 0.35 <= ratio <= 0.65, f"mean RGB baseline {base:.1f}, exposure 0.5 {half:.1f}, ratio {ratio:.2f} (expected ~0.5)"
    worst, _ = _full_delta(_img(request, "RT3D_pass_half"), _img(request, "RT3D_pass_base"))
    assert worst > 20, f"exposure 0.5 frame barely differs from baseline (max delta {worst})"


def test_post_pass_disabled_returns_to_baseline(dia_client, request):
    """SetPassEnabled(false) after the pass ran: capture equals the no-pass baseline again."""
    _setup(dia_client, request)
    worst, count = _full_delta(_img(request, "RT3D_pass_off"), _img(request, "RT3D_pass_base"))
    assert worst <= 2, f"pass disabled but frame differs from baseline: max delta {worst} on {count} channels"


# ---------------------------------------------------------------------------------------------------------------
# Feature B, Instanced Sprites (palettes and layout mirror RenderTarget3DRenderModule.cpp)
# ---------------------------------------------------------------------------------------------------------------
_INK = (42, 36, 32)          # SpriteStyle default inkColour 0xFF20242A
_F1 = (255, 210, 0)
_F2_SECONDARY = (30, 200, 30)
_F3 = (0, 160, 255)
_BEHIND = (255, 128, 0)
_PAL1 = ((255, 200, 0), (0, 200, 255), (200, 0, 255))
_PAL2 = ((10, 255, 10), (255, 10, 255), (255, 255, 10))
_K = (20, 60, 250)
_T = (250, 40, 20)


def _sp(probes, name):
    sp = probes["sprite_probes"]
    assert name in sp, f"sprite probe {name} missing (sprite scenes did not run?): {sorted(sp)}"
    return tuple(sp[name][2:5])


def _mean(a, b):
    return tuple((int(p) + int(q)) / 2.0 for p, q in zip(a, b))


def test_sprite_cutout_depth_and_discard(dia_client, request):
    """AC8: cutout sprites are depth tested against the mesh and write depth; texels below cutoff write none."""
    p = _setup(dia_client, request)
    ref_clear, cube_hidden, cube_f3 = _sp(p, "a_ref_clear"), _sp(p, "a_ref_cube_hidden"), _sp(p, "a_ref_cube_f3")
    assert not _close(cube_hidden, ref_clear, 12), "cube reference equals the clear colour: probe off the cube"
    # In front of the cube: the sprite's opaque half hides the farther sprite's left half.
    assert _close(_sp(p, "a_front_opaque"), _F1, 3), _sp(p, "a_front_opaque")
    # Transparent half writes no depth: the farther sprite, drawn after, shows through (secondary and ink regions).
    assert _close(_sp(p, "a_far_visible_upper"), _F2_SECONDARY, 3), _sp(p, "a_far_visible_upper")
    assert _close(_sp(p, "a_far_visible_lower"), _INK, 3), _sp(p, "a_far_visible_lower")
    # Over the cube edge: opaque half is the sprite, transparent texels show the cube / the clear colour.
    assert _close(_sp(p, "a_f3_opaque"), _F3, 3), _sp(p, "a_f3_opaque")
    assert _close(_sp(p, "a_f3_over_cube"), cube_f3, 12), (_sp(p, "a_f3_over_cube"), cube_f3)
    assert _close(_sp(p, "a_f3_over_clear"), ref_clear, 3), (_sp(p, "a_f3_over_clear"), ref_clear)
    # Behind the cube: hidden where the cube covers it, visible beside it.
    assert _close(_sp(p, "a_behind_hidden"), cube_hidden, 12), (_sp(p, "a_behind_hidden"), cube_hidden)
    assert _close(_sp(p, "a_behind_visible"), _BEHIND, 3), _sp(p, "a_behind_visible")


def test_sprite_unknown_atlas_index_draws_nothing_and_one_draw_per_layer(dia_client, request):
    p = _setup(dia_client, request)
    assert _close(_sp(p, "a_unknown_index"), _sp(p, "a_ref_clear"), 3), _sp(p, "a_unknown_index")
    n = p["sprite_numbers"]
    assert n["a_draw_calls"] == 1 and n["a_instances"] == 5, n          # one cutout draw, translucent empty
    assert n["c_draw_calls"] == 2 and n["c_instances"] == 2, n          # one draw per layer


def test_sprite_palette_regions_and_equal_silhouette(dia_client, request):
    """AC5/6: red/green/blue/black mask regions render primary/secondary/accent/ink; palette swap keeps coverage."""
    p = _setup(dia_client, request)
    for tag, pal in (("b1", _PAL1), ("b2", _PAL2)):
        assert _close(_sp(p, f"{tag}_tl"), pal[0], 2), (tag, "primary", _sp(p, f"{tag}_tl"))
        assert _close(_sp(p, f"{tag}_tr"), pal[1], 2), (tag, "secondary", _sp(p, f"{tag}_tr"))
        assert _close(_sp(p, f"{tag}_bl"), pal[2], 2), (tag, "accent", _sp(p, f"{tag}_bl"))
        assert _close(_sp(p, f"{tag}_br"), _INK, 2), (tag, "ink", _sp(p, f"{tag}_br"))
    assert not _close(_sp(p, "b1_tl"), _sp(p, "b2_tl"), 20)  # the two palettes really differ
    assert p["sprite_numbers"]["b_silhouette_mismatch"] <= 2, p["sprite_numbers"]


def test_sprite_translucent_blends_and_writes_no_depth(dia_client, request):
    """AC9: alpha 0.5 = mean with what is behind; a farther cutout drawn after is not hidden by the quad."""
    p = _setup(dia_client, request)
    clear = _sp(p, "c_clear")
    for tag in ("c", "d"):
        # Over the clear colour: the mean of translucent and clear.
        assert all(abs(a - b) <= 4 for a, b in zip(_sp(p, f"{tag}_t_only"), _mean(_T, clear))), (tag, _sp(p, f"{tag}_t_only"), _mean(_T, clear))
        assert _close(_sp(p, f"{tag}_k_only"), _K, 3), (tag, _sp(p, f"{tag}_k_only"))
    # Normal order (translucent after cutout): blends with the cutout sprite behind it.
    assert all(abs(a - b) <= 4 for a, b in zip(_sp(p, "c_overlap"), _mean(_T, _K))), (_sp(p, "c_overlap"), _mean(_T, _K))
    # Swapped order (cutout drawn after the translucent): the farther cutout is NOT occluded by the quad's depth.
    assert _close(_sp(p, "d_overlap"), _K, 3), _sp(p, "d_overlap")


def test_sprite_rigid_still_flexible_moves(dia_client, request):
    """AC10: between two times the rigid instance is pixel-identical and the flexible one changes."""
    p = _setup(dia_client, request)
    n = p["sprite_numbers"]
    assert n["e_rigid_max_delta"] <= 2, n
    assert n["e_flex_diff_pixels"] > 500, n


def test_sprite_ground_aligned_flat_circle_and_rotated_square(dia_client, request):
    """AC17: a groundAligned decal over a flat plane covers a circle of diameter `scale` centred on the foot."""
    p = _setup(dia_client, request)
    n = p["sprite_numbers"]
    exp = n["g_expected_px"]
    assert exp > 80, n
    clear = _sp(p, "g_clear")
    assert abs(n["g_width_px"] - exp) <= 8 and abs(n["g_height_px"] - exp) <= 8, n      # circle diameter == scale
    assert _close(_sp(p, "g_circle_centre"), _PAL1[0], 3), _sp(p, "g_circle_centre")
    assert _close(_sp(p, "g_circle_corner"), clear, 3), _sp(p, "g_circle_corner")        # square corner is outside the circle
    assert _close(_sp(p, "g_circle_outside"), clear, 3), _sp(p, "g_circle_outside")
    # Quarter turn (phaseSeed 0.25): square of side `scale` centred on the foot, quadrants rotated.
    assert abs(n["g_square_width_px"] - exp) <= 8 and abs(n["g_square_height_px"] - exp) <= 8, n
    assert _close(_sp(p, "g_sq_ru"), _PAL1[2], 3), ("accent", _sp(p, "g_sq_ru"))
    assert _close(_sp(p, "g_sq_lu"), _PAL1[0], 3), ("primary", _sp(p, "g_sq_lu"))
    assert _close(_sp(p, "g_sq_ld"), _PAL1[1], 3), ("secondary", _sp(p, "g_sq_ld"))
    assert _close(_sp(p, "g_sq_rd"), _INK, 3), ("ink", _sp(p, "g_sq_rd"))
    assert _close(_sp(p, "g_sq_outside"), clear, 3), _sp(p, "g_sq_outside")


def test_sprite_ground_aligned_not_hidden_on_gentle_slope(dia_client, request):
    """AC17: on a 4 degree slope the decal shows on both sides of its centre at the default bias; with bias 0 it does not."""
    p = _setup(dia_client, request)
    decal, terrain = (0, 160, 255), _BEHIND
    for k in ("h_up", "h_down", "h_centre"):
        assert _close(_sp(p, k), decal, 3), (k, _sp(p, k))
    assert _close(_sp(p, "h_terrain"), terrain, 3), _sp(p, "h_terrain")
    # Negative control: without the bias the half of the decal that is behind the slope is hidden by it.
    hidden = [k for k in ("i_up", "i_down") if _close(_sp(p, k), terrain, 3)]
    assert hidden, (_sp(p, "i_up"), _sp(p, "i_down"))
    assert _close(_sp(p, "i_terrain"), terrain, 3)


_PAINTED = ((200, 100, 50), (30, 180, 220), (240, 240, 60), (0, 0, 0))   # tl, tr, bl, br of the painted cell
_J_TINT = (128, 255, 64)


def test_sprite_direct_colour_tint_black_and_mixed_with_masked(dia_client, request):
    """AC18: directColour shows texel colours (white tint = unchanged, else multiplied, black stays black), mixed with masked."""
    p = _setup(dia_client, request)
    quads = ("_tl", "_tr", "_bl", "_br")
    tinted = tuple(tuple(round(c * t / 255.0) for c, t in zip(px, _J_TINT)) for px in _PAINTED)
    for prefix in ("j_white", "j_trans"):
        for q, exp in zip(quads, _PAINTED):
            assert _close(_sp(p, prefix + q), exp, 2), (prefix + q, _sp(p, prefix + q), exp)
    for q, exp in zip(quads, tinted):
        assert _close(_sp(p, "j_tint" + q), exp, 2), ("j_tint" + q, _sp(p, "j_tint" + q), exp)
    # Black is not replaced by ink (the masked path would give _INK).
    assert not _close(_sp(p, "j_white_br"), _INK, 2)
    # The masked instance of another cell in the same layer still decodes its palette.
    assert _close(_sp(p, "j_mask_tl"), _PAL1[0], 2), _sp(p, "j_mask_tl")
    assert _close(_sp(p, "j_mask_tr"), _PAL1[1], 2), _sp(p, "j_mask_tr")
    assert _close(_sp(p, "j_mask_bl"), _PAL1[2], 2), _sp(p, "j_mask_bl")
    assert _close(_sp(p, "j_mask_br"), _INK, 2), _sp(p, "j_mask_br")
    n = p["sprite_numbers"]
    assert n["j_draw_calls"] == 2 and n["j_instances"] == 4, n    # one draw per layer, masked + direct share the cutout draw


def test_sprite_captures_match_target_readback(dia_client, request):
    """The presented backbuffer shows the same sprite pixels the scene target holds."""
    p = _setup(dia_client, request)
    for tag, prefix in (("RT3D_spr_a", "a_"), ("RT3D_spr_b1", "b1_"), ("RT3D_spr_c", "c_"), ("RT3D_spr_d", "d_")):
        img = _img(request, tag)
        checked = 0
        for name, v in p["sprite_probes"].items():
            if name.startswith(prefix):
                assert _close(_px(img, v[:2]), tuple(v[2:5]), 4), (tag, name, _px(img, v[:2]), v)
                checked += 1
        assert checked >= 4, (tag, checked)


def _hf(probes):
    assert "heightfield" in probes, "heightfield numbers missing (heightfield scene did not run?)"
    return probes["heightfield"]


def test_heightfield_draws_every_chunk_without_holes(dia_client, request):
    """Feature E AC4/AC8: all 9 chunks submitted, no clear-colour pixel inside the projected field."""
    hf = _hf(_setup(dia_client, request))
    assert hf["chunks"] == 9 and hf["drawn"] == 9, hf
    assert hf["interior_points"] >= 40, hf
    assert hf["interior_clear"] == 0, hf


def test_heightfield_chunk_borders_have_no_cracks(dia_client, request):
    """Feature E AC8: pixels either side of (and on) every chunk border are covered and continuous."""
    hf = _hf(_setup(dia_client, request))
    assert hf["border_pairs"] >= 200, hf
    assert hf["border_clear"] == 0, hf
    # A crack or a displacement mismatch shows as a step larger than the shading change over the same distance
    # inside a chunk; the border may not be worse than the mid-chunk baseline by more than a small margin.
    assert hf["border_max_diff"] <= hf["interior_max_diff"] + 8, hf
    assert hf["border_max_diff"] <= 60, hf


def test_heightfield_capture_is_not_the_clear_colour(dia_client, request):
    """Taste-check capture RT3D_hf.png exists and shows more than the clear colour."""
    p = _setup(dia_client, request)
    img = _img(request, "RT3D_hf")
    clear = _px(img, (img.width - 40, img.height // 2))
    covered = sum(1 for y in range(0, img.height, 6) for x in range(0, img.width, 6)
                  if not _close(_px(img, (x, y)), clear, 8))
    assert covered > 300, covered


def test_heightfield_horizon_skirt_never_shows_the_void(dia_client, request):
    """Feature E AC5: tilted 70 degrees from vertical, nothing below the horizon region is the clear colour with the
    skirt on; with the skirt off the same region does show it (negative control)."""
    hf = _hf(_setup(dia_client, request))
    assert hf["skirt_edge_y"] > hf["horizon_y"] >= 0, hf          # the skirt edge lies below the horizon line
    assert hf["horizon_on_probes"] >= 200, hf
    assert hf["horizon_on_clear"] == 0, hf
    assert hf["horizon_off_probes"] == hf["horizon_on_probes"], hf
    assert hf["horizon_off_clear"] > hf["horizon_off_probes"] // 10, hf   # the control actually sees the void


def test_heightfield_horizon_captures_exist_and_differ(dia_client, request):
    """Taste-check captures RT3D_hf_horizon.png (skirt on) and RT3D_hf_horizon_off.png exist and differ."""
    p = _setup(dia_client, request)
    on = _img(request, "RT3D_hf_horizon")
    off = _img(request, "RT3D_hf_horizon_off")
    sky = _px(on, (on.width // 2, 4))
    differing = sum(1 for y in range(0, on.height, 6) for x in range(0, on.width, 6)
                    if not _close(_px(on, (x, y)), _px(off, (x, y)), 8))
    assert differing > 300, differing
    assert _close(_px(off, (off.width // 2, 4)), sky, 8)           # sky is the clear colour in both


# ---- Feature D (Post-Process Stack): composite of the heightfield scene, read back from the stack's output target ----
# Constants the stage holds too (RenderTarget3DRenderModule.cpp, kPs*): haze colour, ink colour, sky colours.
_PS_HAZE = (200, 220, 255)
_PS_INK = (255, 0, 255)


def _post(probes):
    assert "post" in probes, "post-stack numbers missing (the PostStack phase did not run?)"
    return probes["post"]


def _dist(a, b):
    return sum(abs(int(p) - int(q)) for p, q in zip(a, b))


def test_post_stack_all_effects_off_is_identity(dia_client, request):
    """Feature D AC1: every effect off -> the composite equals the plain scene at every sampled pixel."""
    ps = _post(_setup(dia_client, request))
    assert ps["a_samples"] >= 500, ps
    assert ps["a_max_delta"] <= 2, ps
    assert not _close(_sp(_setup(dia_client, request), "ps_a_post_centre"), (0, 0, 0), 4)


def test_post_stack_silhouettes_ink_edges_but_not_flat_terrain(dia_client, request):
    """Feature D silhouettes: no ink pixel inside a smooth terrain region; ink is drawn along the field outline."""
    ps = _post(_setup(dia_client, request))
    assert ps["b_flat_samples"] >= 400, ps
    assert ps["b_ink_flat"] == 0, ps
    assert ps["b_ink_total"] >= 150, ps      # positive control: the outline exists, so the flat-region check can fail


def test_post_stack_sky_gradient_and_horizon_ridge_outlined(dia_client, request):
    """Feature D sky + silhouettes: horizon camera -> sky pixels get the gradient (not the clear colour) and the
    far edge of the field/skirt is outlined with ink."""
    p = _setup(dia_client, request)
    ps = _post(p)
    scene_top, sky_top, sky_low = _sp(p, "ps_c_scene_top"), _sp(p, "ps_c_sky_top"), _sp(p, "ps_c_sky_low")
    assert _dist(sky_top, scene_top) > 40, (sky_top, scene_top)       # the clear colour was replaced
    assert _dist(sky_top, sky_low) > 20, (sky_top, sky_low)           # a gradient, not one flat colour
    assert ps["c_band_samples"] >= 200, ps
    assert ps["c_ink_band"] >= 100, ps                                # ink along the horizon edge, near side


def test_post_stack_haze_fades_towards_haze_colour_with_distance(dia_client, request):
    """Feature D haze: the share of the haze colour mixed in grows monotonically near -> mid -> far."""
    p = _setup(dia_client, request)
    k = []
    for tag in ("near", "mid", "far"):
        scene, post = _sp(p, f"ps_d_scene_{tag}"), _sp(p, f"ps_d_{tag}")
        k.append(1.0 - _dist(post, _PS_HAZE) / max(1, _dist(scene, _PS_HAZE)))   # 0 = unhazed, 1 = fully haze colour
    assert k[0] > 0.15, k                       # haze reaches the near terrain at all
    assert k[0] + 0.01 < k[1] < k[2] - 0.01, k


def test_post_stack_vignette_darkens_corner_not_centre(dia_client, request):
    """Feature D vignette: the corner is darker than the scene there; the centre is unchanged."""
    p = _setup(dia_client, request)
    corner, scene_corner = _sp(p, "ps_e_corner"), _sp(p, "ps_e_scene_corner")
    centre, scene_centre = _sp(p, "ps_e_centre"), _sp(p, "ps_e_scene_centre")
    assert sum(corner) + 20 < sum(scene_corner), (corner, scene_corner)
    assert sum(corner) < sum(centre), (corner, centre)
    assert _close(centre, scene_centre, 6), (centre, scene_centre)


def test_post_stack_code_pass_runs_after_composite_and_keeps_identity(dia_client, request):
    """Feature D AC12 on the real frame path: the pipeline file lists post/stack (enabled), an IPostPass registered
    after the composite is called every frame with the composite's colour, the scene depth and the composite view,
    and the stack with a pass registered (intermediate target path) still equals the scene with every effect off."""
    ps = _post(_setup(dia_client, request))
    assert ps["f_stack_enabled"] == 1, ps
    assert ps["f_pass_calls"] >= 15, ps
    assert ps["f_pass_valid"] == ps["f_pass_calls"], ps
    assert ps["f_identity_samples"] >= 500, ps
    assert ps["f_identity_max_delta"] <= 2, ps


def test_post_stack_disabled_in_pipeline_file_presents_the_plain_scene(dia_client, request):
    """SetPassEnabled(stack, false): IsPostStackEnabled is false, the stage skips the stack (the pass is no longer
    called) and the backbuffer capture shows the scene colours the target holds."""
    p = _setup(dia_client, request)
    ps = _post(p)
    assert ps["g_stack_enabled"] == 0, ps
    assert ps["g_pass_calls"] == 0, ps
    img = _img(request, "RT3D_ps_off")
    checked = 0
    for name, v in p["sprite_probes"].items():
        if name.startswith("ps_g_off_"):
            assert _close(_px(img, v[:2]), tuple(v[2:5]), 4), (name, _px(img, v[:2]), v)
            checked += 1
    assert checked == 6, checked


def test_post_stack_reports_bgfx_post_ms(dia_client, request):
    """AC14: the stack's CPU submit time reaches the bgfx.post_ms gauge (stage-registered) over every composited frame."""
    ps = _post(_setup(dia_client, request))
    assert ps["post_ms_samples"] >= 50, ps
    assert ps["post_ms_max"] > 0.0, ps
    assert ps["post_ms_mean"] > 0.0, ps


# ---- Feature G: Instanced Meshes (probes "instanced" + sprite_probes mi_*) ----
# Constants the stage holds too (RenderTarget3DRenderModule.cpp, kMi*).
_MI_MANY = 50 * 24          # kMiManyCols * kMiManyRows


def _mi(probes):
    assert "instanced" in probes, "instanced-mesh numbers missing (the Instanced phase did not run?)"
    return probes["instanced"]


def _width(box):
    return box[1] - box[0]


def _height(box):
    return box[3] - box[2]


def test_instanced_matches_the_normal_draw_within_two_levels(dia_client, request):
    """AC3 + AC5: one instance at the cube's transform (and at an off-centre rotated one) gives the same pixels as the
    normal MeshRenderer draw of the sim half: same silhouette, lit values within 2/255 per channel. Negative control:
    the same instance moved by half a unit does not match."""
    m = _mi(_setup(dia_client, request))
    assert m["p1_calls"] == 1 and m["p1_instances"] == 1, m
    for tag in ("p1", "p2"):
        assert m[f"{tag}_covered"] > 5000, m                                              # a real image, not two empty ones
        assert m[f"{tag}_max_delta"] <= 2, m
        assert m[f"{tag}_mismatch"] <= max(8, m[f"{tag}_covered"] * 0.002), m
    assert m["moved_mismatch"] > 0.05 * m["moved_covered"], m                             # the check can fail


def test_instanced_position_scale_and_yaw(dia_client, request):
    """AC3: the silhouette of an instance is the hull of the projected corners of the cube under T * Ry * S. A yaw of
    45 degrees widens it (negative control); a quarter turn of a cube is the same image; scale 2 is wider than scale 1."""
    m = _mi(_setup(dia_client, request))
    for name in ("box_p1", "box_y0", "box_y45", "box_y90"):
        meas, exp = m[name][:4], m[name][4:]
        assert meas[0] >= 0, (name, m[name])
        assert all(abs(a - b) <= 3 for a, b in zip(meas, exp)), (name, m[name])
    assert abs(_width(m["box_y45"][4:]) - _width(m["box_y0"][4:])) >= 20, m   # the expectation separates yaw 0 from 45
    assert _width(m["box_y45"][:4]) >= _width(m["box_y0"][:4]) + 20, m        # and so does the picture
    assert abs(_width(m["box_y90"][:4]) - _width(m["box_y0"][:4])) <= 2, m
    assert m["y90_max_delta"] <= 2 and m["y90_mismatch"] <= 8, m
    assert _width(m["box_p1"][:4]) > 1.8 * _width(m["box_y0"][:4]), m          # scale 2 vs scale 1
    assert _height(m["box_p1"][:4]) > 1.8 * _height(m["box_y0"][:4]), m


def test_instanced_tint_and_variant_colours(dia_client, request):
    """AC4: tint multiplies the material colour, a variant in range recolours (table x tint), an out-of-range variant
    draws like variant 0."""
    p = _setup(dia_client, request)
    base, red, v1 = _sp(p, "mi_tint_base"), _sp(p, "mi_tint_red"), _sp(p, "mi_var1_green")
    v2t, oor = _sp(p, "mi_var2_x_tint"), _sp(p, "mi_var_oor")
    assert min(base) > 60, base                                                  # lit and unsaturated: the ratios below mean something
    assert abs(red[0] - base[0]) <= 8 and red[1] <= 20 and red[2] <= 20, (red, base)         # tint (255,0,0)
    assert abs(v1[1] - base[1]) <= 8 and v1[0] <= 20 and v1[2] <= 20, (v1, base)             # variant 1 = (0,255,0)
    assert abs(v2t[0] - 0.5 * base[0]) <= 14 and abs(v2t[1] - 0.5 * base[1]) <= 14 and v2t[2] <= 20, (v2t, base)   # (255,128,0) x (128,255,255)
    assert _close(oor, base, 4), (oor, base)                                     # out of range = variant 0
    assert not _close(oor, v1, 30), (oor, v1)                                    # and not variant 1: the check can fail


def test_instanced_many_is_one_draw_and_reports_gauges(dia_client, request):
    """AC2 + AC8: 1200 instances on a grid are one draw call; every instance is on screen, gaps between them are clear;
    the gauges bgfx.mesh_instances_drawn / bgfx.mesh_instance_draws hold the last Draw's counters."""
    m = _mi(_setup(dia_client, request))
    assert m["many_calls"] == 1 and m["many_instances"] == _MI_MANY, m
    assert m["many_gauge_instances"] == _MI_MANY and m["many_gauge_draws"] == 1, m
    assert m["many_centres"] >= 1000, m
    assert m["many_covered"] == m["many_centres"], m
    assert m["many_gaps"] >= 8 and m["many_gaps_clear"] == m["many_gaps"], m       # the coverage check can fail


def test_instanced_layer_depth_test_and_unknown_layer(dia_client, request):
    """AC7: bound to opaque the instance depth-tests against the cube (hidden behind it, drawn in front of it); an
    unknown layer draws nothing (counters 0, image empty) and does not crash."""
    m = _mi(_setup(dia_client, request))
    assert m["hidden_calls"] == 1 and m["hidden_instances"] == 1, m
    assert m["layer_hidden_diff"] == 0, m                       # identical to the cube alone
    assert m["front_calls"] == 1 and m["front_instances"] == 1, m
    assert m["layer_front_diff"] > 2000, m                      # negative control: the same instance in front shows
    assert m["unknown_calls"] == 0 and m["unknown_instances"] == 0, m
    assert m["unknown_covered"] == 0, m
