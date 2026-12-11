"""ToonShading E2E showcase task 7 (AC 2, 3, 5, 6): the stage's end-of-hold capture, compared and measured.

The stage pins time and seed (stage.pinTime, stage.pinnedTime, stage.seed), so every run of the stage produces the same
frame. The only capture the stage takes is the one at the end of its hold, so each variant below is one stage run: the
attributes are set over cluichetest.toonshading.set right after the checkpoint passes (frame ~10, long before the end
of the hold) and the capture is read when it lands.

  AC 5  default capture vs Cluiche/Assets/CluicheTest/captures/reference/ToonShading_golden.png, field crop only
        (the debug panel on the left carries live text), tolerance 1/255 on a 3x3 mean, with up to _FLIP_SHARE of
        blocks allowed over it (single pixels on hard edges can flip run to run)
  AC 6  light.bandCount changed -> the frame differs from the golden by more than the tolerance
  AC 3  restore after the change -> the frame is the golden again
  AC 2  per technique, toggle off (stage.<technique>On = 0) removes that technique's measurable contribution:
          hatch    strokes darken the shadowed surface: where frames differ, hatch-on pixels are darker
          palette  colour bands: chroma collapses (only shadow tint and water keep some)
          ink      iso-line ink: pixels that differ are darker with ink on
          grain    paper grain: with hatch, ink and contours off, per-pixel noise (second difference) vanishes
Record the golden by copying a run capture (Cluiche/out/CluicheTest/captures/run/ToonShadingTestStage.png) after
viewing it.
"""
import shutil
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "cellfield_render"))
import cf_png  # noqa: E402

_STAGE = "ToonShadingTestStage"
_CHECKPOINT = "test.toon_shading.passed"
_SET = "cluichetest.toonshading.set"
_RESTORE = "cluichetest.toonshading.restore"

# The field, without the debug panel (x < ~530) and the status bar (bottom ~40 rows).
_X0, _X1, _Y0, _Y1 = 560, 2740, 0, 1100

_cache = {}


def _png_path(request):
    return Path(request.config._dia_repo_root) / "Cluiche" / "out" / "CluicheTest" / "captures" / "run" / f"{_STAGE}.png"


def _field(img):
    return [bytes(r[_X0 * 4:_X1 * 4]) for r in img.rows[_Y0:_Y1]]


def _run(c, request, name, steps):
    """One stage run: steps are ('set', key, value) or ('restore',) applied once the stage is up; returns the field crop."""
    if name in _cache:
        return _cache[name]
    png = _png_path(request)
    if png.exists():
        png.unlink()
    c.navigate_to(_STAGE)
    try:
        result = c.poll_checkpoint(_CHECKPOINT, timeout_s=30.0, expected_stage=_STAGE)
        assert result.get("passed"), f"checkpoint failed: {result}"
        for s in steps:
            reply = c.send_command(_RESTORE, {}) if s[0] == "restore" else c.send_command(_SET, {"key": s[1], "value": s[2]})
            assert "error" not in reply, (s, reply)
        deadline = time.time() + 90.0
        while time.time() < deadline and not png.exists():
            time.sleep(0.5)
        assert png.exists(), f"no capture written at {png}"
        time.sleep(1.0)  # let the PNG finish writing
        img = cf_png.read_png(png)
    finally:
        c.abort_stage()
        c.navigate_to("Boot")
    _cache[name] = _field(img)
    return _cache[name]


def _sets(**kv):
    return [("set", k.replace("_", ".", 1), v) for k, v in kv.items()]


def _golden(request):
    ref = Path(request.config._dia_repo_root) / "Cluiche" / "Assets" / "CluicheTest" / "captures" / "reference" / "ToonShading_golden.png"
    assert ref.exists(), f"golden missing: {ref} (copy a viewed run capture there)"
    return _field(cf_png.read_png(ref))


def _block_deltas(a, b):
    """Per-channel differences between 3x3 block means, one value (the worst channel) per block that differs."""
    assert len(a) == len(b)
    out = []
    for y in range(0, len(a) - 2, 3):
        if a[y] == b[y] and a[y + 1] == b[y + 1] and a[y + 2] == b[y + 2]:
            continue
        w = min(len(a[y]), len(b[y])) // 12
        for x in range(0, w):
            worst = 0.0
            for ch in range(3):
                sa = sb = 0
                for dy in range(3):
                    ra, rb = a[y + dy], b[y + dy]
                    for dx in range(3):
                        i = (x * 3 + dx) * 4 + ch
                        sa += ra[i]
                        sb += rb[i]
                worst = max(worst, abs(sa - sb) / 9.0)
            if worst > 0.0:
                out.append(worst)
    return out


def _block_count(rows):
    return (len(rows) // 3) * (len(rows[0]) // 12)


def _max_mean_delta(a, b):
    """Largest per-channel difference between 3x3 block means (0 when every row is byte-identical)."""
    return max(_block_deltas(a, b), default=0.0)


def _over_tol_share(a, b):
    """Share of 3x3 blocks whose mean differs by more than _TOL in any channel."""
    return sum(1 for d in _block_deltas(a, b) if d > _TOL) / _block_count(a)


def _diff_share(a, b, thresh=24):
    """Share of sampled pixels (every 3rd) whose summed channel difference exceeds thresh."""
    diff = total = 0
    for y in range(0, len(a), 3):
        ra, rb = a[y], b[y]
        total += len(ra) // 12
        if ra == rb:
            continue
        for x in range(0, len(ra), 12):
            if sum(abs(ra[x + i] - rb[x + i]) for i in range(3)) > thresh:
                diff += 1
    return diff / total


def _colours(rows):
    cols = set()
    for y in range(0, len(rows), 3):
        r = rows[y]
        for x in range(0, len(r), 12):
            cols.add((r[x] >> 5, r[x + 1] >> 5, r[x + 2] >> 5))
    return len(cols)


def _chroma(rows):
    """Mean per-pixel chroma (max channel - min channel), 0..255. A grey ramp has ~0."""
    total = n = 0
    for y in range(0, len(rows), 3):
        r = rows[y]
        for x in range(0, len(r), 12):
            c = (r[x], r[x + 1], r[x + 2])
            total += max(c) - min(c)
            n += 1
    return total / max(n, 1)


def _grain_share(rows):
    """Share of pixels whose second difference along x is 2 or more (grain is per-pixel noise; flat bands and smooth
    gradients have a second difference of 0 or 1)."""
    noisy = total = 0
    for y in range(0, len(rows), 3):
        r = rows[y]
        for x in range(1, len(r) // 4 - 1, 2):
            i = x * 4
            d = max(abs(r[i - 4 + c] - 2 * r[i + c] + r[i + 4 + c]) for c in range(3))
            total += 1
            if d >= 2:
                noisy += 1
    return noisy / total


def _mean_lum_where_differs(a, b):
    """Mean luminance of a's and b's pixels where the two frames differ (sampled)."""
    la = lb = n = 0
    for y in range(0, len(a), 3):
        ra, rb = a[y], b[y]
        if ra == rb:
            continue
        for x in range(0, len(ra), 12):
            sa, sb = ra[x] + ra[x + 1] + ra[x + 2], rb[x] + rb[x + 1] + rb[x + 2]
            if abs(sa - sb) > 24:
                la += sa
                lb += sb
                n += 1
    assert n > 0
    return la / n, lb / n


_TOL = 1.0  # 1/255 on a 3x3 mean
# Share of 3x3 blocks allowed over _TOL. Pixels that sit exactly on a hard band or hatch-stroke edge can land on
# the other side run to run (seen: up to ~0.1% of blocks with form lines and coast ink); a real look change moves > 5%.
_FLIP_SHARE = 0.002


def test_default_capture_matches_golden(dia_client, request):
    """AC 5 (and AC 4: the golden was recorded in a separate run, so two runs agree)."""
    share = _over_tol_share(_run(dia_client, request, "base", []), _golden(request))
    assert share <= _FLIP_SHARE, f"golden mismatch: {share:.4%} of 3x3 blocks differ by more than {_TOL}/255"


def test_param_change_differs_then_restore_returns_exactly(dia_client, request):
    """AC 6: light.bandCount 3 -> 6 changes the frame beyond the tolerance. AC 3: set then restore returns the golden."""
    golden = _golden(request)
    changed = _run(dia_client, request, "band", [("set", "light.bandCount", 6)])
    assert _max_mean_delta(changed, golden) > _TOL
    assert _diff_share(changed, golden) > 0.05, "bandCount change barely changed the frame"
    restored = _run(dia_client, request, "restored", [("set", "light.bandCount", 6), ("set", "ink.softness", 2.5), ("restore",)])
    share = _over_tol_share(restored, golden)
    assert share <= _FLIP_SHARE, f"restore did not return the golden frame: {share:.4%} of 3x3 blocks differ"


def test_hatch_toggle(dia_client, request):
    """AC 2 hatch: strokes darken the shadowed surface; off, those pixels are lighter and the frame differs."""
    on = _run(dia_client, request, "base", [])
    off = _run(dia_client, request, "hatch_off", [("set", "stage.hatchOn", 0)])
    assert _diff_share(on, off) > 0.1   # hatch is limited to shadow (stage.hatchThreshold), ~0.2 of the field
    lum_on, lum_off = _mean_lum_where_differs(on, off)
    assert lum_on < 0.9 * lum_off, (lum_on, lum_off)


def test_palette_toggle(dia_client, request):
    """AC 2 palette: with the bands on the frame carries several colours (ochre, olive, terracotta, grey); off, only the grey ramp."""
    on = _run(dia_client, request, "base", [])
    off = _run(dia_client, request, "palette_off", [("set", "stage.paletteOn", 0)])
    assert _colours(on) >= 30, _colours(on)   # muted cartoon palette: fewer, flatter colours (~48)
    assert _chroma(on) > 20.0, _chroma(on)
    # Off, only the shadow tint and the water colour keep some chroma (~1/3 of on).
    assert _chroma(off) < 0.5 * _chroma(on), (_chroma(on), _chroma(off))


def test_ink_toggle(dia_client, request):
    """AC 2 ink: iso-line ink is dark linework: where the frames differ the ink-on pixels are darker."""
    on = _run(dia_client, request, "base", [])
    off = _run(dia_client, request, "ink_off", [("set", "stage.inkOn", 0)])
    assert _diff_share(on, off) > 0.002
    lum_on, lum_off = _mean_lum_where_differs(on, off)
    assert lum_on < 0.6 * lum_off, (lum_on, lum_off)


def test_grain_toggle(dia_client, request):
    """AC 2 grain: with hatch, ink and contours off the bands are flat or smooth; grain adds per-pixel noise, off removes it."""
    quiet = [("set", "stage.hatchOn", 0), ("set", "stage.inkOn", 0), ("set", "stage.contoursOn", 0)]
    on = _run(dia_client, request, "grain_on", quiet)
    off = _run(dia_client, request, "grain_off", quiet + [("set", "stage.grainOn", 0)])
    g_on, g_off = _grain_share(on), _grain_share(off)
    assert g_on > 0.3, (g_on, g_off)
    assert g_off < 0.5 * g_on, (g_on, g_off)
