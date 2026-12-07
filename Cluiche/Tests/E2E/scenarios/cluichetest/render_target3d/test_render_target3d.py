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
         "RT3D_pass_base", "RT3D_pass_on", "RT3D_pass_half", "RT3D_pass_off")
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


def _full_delta(a, b):
    assert (a.width, a.height) == (b.width, b.height)
    return cf_png.max_channel_delta(a.rows, b.rows)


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
