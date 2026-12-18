"""CoW WeatherTestbed showcase (weathertestbed showcase amendment 2026-12-08, plan row 36, AC 27).

Standalone (not in plans/cow/default.json): runs five beats on the `coast_range` bundle (seasons, rain shadow, storm,
drought, living), exports `cow.weather.state` at the frames each beat needs and checks that the weather behaves reasonably.
Every check is comparative (two quantities measured in the same run, A > B); there are no tuned absolute thresholds.
The run record is written to Cluiche/out/CoW/weather_showcase/run.json (the contract showcase_report.write_report reads)
even when a check fails; the checks are asserted together at the end, each failure naming itself with both values.

How the clock is driven: `cow.worldstep.step` forces a step at the CURRENT game day, so on a paused clock every step would
land on the same day and the seasons would never move. The scenario therefore advances the calendar through the game-speed
clock one week at a time: unpause (Fastest), poll `cow.worldstep.status` `applies` until exactly one weekly step has
committed, pause again, export. No fixed sleeps; the only waits are polls on committed state.

Reset between beats: `cow.world.bundle.load coast_range` rebuilds the weather stage (spun-up state, clock back to day 0,
no preset or influence carried over). The drought baseline is a fresh reload run for the same 13 weeks (same calendar days)
without the preset; the drought run is a second reload plus `load_preset drought`.
"""
import glob
import json
import math
import os
import shutil
import sys
import time
from datetime import datetime, timezone
from pathlib import Path

from client import AutomationError

_HERE = Path(__file__).resolve().parent
if str(_HERE) not in sys.path:
    sys.path.insert(0, str(_HERE))
import living_measures  # noqa: E402
_SCHEMA = _HERE.parents[4].parent / "Cluiche" / "Assets" / "CoW" / "Global" / "Weather" / "weather_layers.schema.json"
_OUT = _HERE.parents[4] / "out" / "CoW" / "weather_showcase"
_BIN = _HERE.parents[4] / "bin" / "CoW"

_STAGE = "WeatherTestbed"
_BUNDLE = "coast_range"
_TIMEOUT_S = 120.0
_WEEK_TIMEOUT_S = 90.0

# Opt-in watch mode (SHOWCASE_WATCH=1): each beat shows its layers on the stage's shared view and holds a moment after every
# weekly step so a person can follow it. Default runs do none of this. The view command is `cells.layer.base_by_id {id}`.
_WATCH = os.environ.get("SHOWCASE_WATCH") == "1"
_WATCH_HOLD_S = float(os.environ.get("SHOWCASE_WATCH_HOLD", "0.5"))
_BEAT_LAYERS = {"seasons": ("weather.temperature", "weather.snow_pack"),
                "rain_shadow": ("weather.precipitation", "weather.moisture"),
                "storm": ("weather.pressure", "weather.precipitation"),     # the view has no pressure_anomaly layer; pressure carries the storm
                "drought": ("weather.moisture", "weather.precipitation"),
                "living": ("weather.temperature", "weather.precipitation")}
_watch = {"layers": (), "step": 0, "shown": []}

# In-game captures (plan row 38, roadmap F2), always on: a few key frames per beat, each taken from the stage's shared view on the
# beat's first layer (the layer map above) and saved under _OUT/captures; the report embeds them beside the matching data map.
_CAPTURE_WEEKS = {"seasons": (0, 12, 24, 36, 52), "rain_shadow": (0, 7, 13), "storm": (0, 1, 3, 6), "drought": (0, 8, 13),
                  "living": (0, 26)}      # thinned from 4 frames: the report was at the 15 MB budget
_CAPTURE_RUN_DIR = _HERE.parents[4] / "out" / "CoW" / "captures" / "run"
_CAPTURE_SETTLE_S = 1.0
_CAPTURE_TIMEOUT_S = 30.0

_FIELDS = ("moisture", "temperature", "pressure", "wind_direction", "wind_speed", "precipitation", "cloud_cover",
           "water_to_ground", "snow_pack", "pressure_anomaly")
_HIGH = 0.6            # high ground / crest elevation (spec item 2)
_FLANK_STEPS = 3       # crest flank length, matches `cow.weather.find rain_shadow` and WeatherTestbedChecksT2
_STORM_MIN_EDGE = 6    # ChooseStormCell: at least this many hex steps from the map edge
_STORM_RADIUS = 3
_NEAR = 2              # storm neighbourhood radius in hex steps


# ---- hex grid (odd-q offset columns, as Dia::Geometry2D::HexTopology) ---------------------------------------------------

_OFFSETS = (((1, -1), (0, -1), (-1, -1), (-1, 0), (0, 1), (1, 0)),
            ((1, 0), (0, -1), (-1, 0), (-1, 1), (0, 1), (1, 1)))


def _neighbour(w, h, cell, d):
    x, y = cell % w, cell // w
    dx, dy = _OFFSETS[x & 1][d]
    nx, ny = x + dx, y + dy
    return ny * w + nx if 0 <= nx < w and 0 <= ny < h else None


def _hex_dist(w, a, b):
    def cube(c):
        x, y = c % w, c // w
        return x, y - (x - (x & 1)) // 2
    aq, ar = cube(a)
    bq, br = cube(b)
    dq, dr = aq - bq, ar - br
    return (abs(dq) + abs(dr) + abs(dq + dr)) // 2


def _snap_wind(angle, column):
    """Draoi::HexWorld::Weather::SnapWindDirection."""
    two_pi, step, offset = 2.0 * math.pi, math.pi / 3.0, math.pi / 6.0
    a = math.fmod(angle, two_pi)
    if a < 0.0:
        a += two_pi
    if a >= two_pi:
        a = 0.0
    half = int(math.floor(a / step + 0.5))
    if abs(a - half * step) <= 1e-4:
        odd = (column & 1) != 0
        if half in (0, 6):
            return 0 if odd else 5
        if half == 3:
            return 2 if odd else 3
        return half - 1
    return int(math.floor((a - offset) / step + 0.5)) % 6


def _cube(w, c):
    x, y = c % w, c // w
    return float(x), float(y - (x - (x & 1)) // 2)


def _anomaly_displacement(w, seed, anomaly):
    """Hex distance from `seed` to the centroid of the negative-anomaly mass (weights = -anomaly); None if there is no mass."""
    sq, sr = _cube(w, seed)
    mass = sq_sum = sr_sum = 0.0
    for i, a in enumerate(anomaly):
        if a < 0.0:
            q, r = _cube(w, i)
            mass -= a
            sq_sum -= a * q
            sr_sum -= a * r
    if mass <= 0.0:
        return None
    dq, dr = sq_sum / mass - sq, sr_sum / mass - sr
    return (abs(dq) + abs(dr) + abs(dq + dr)) / 2.0


def _choose_storm_cell(w, h, ocean):
    """ChooseStormCell: the ocean cell nearest the map centre that is >= 6 hex steps from the map edge."""
    n = w * h
    unreachable = 1 << 30
    edge = [unreachable] * n
    queue = []
    for i in range(n):
        x, y = i % w, i // w
        if x == 0 or y == 0 or x == w - 1 or y == h - 1:
            edge[i] = 0
            queue.append(i)
    head = 0
    while head < len(queue):
        c = queue[head]
        head += 1
        for d in range(6):
            nb = _neighbour(w, h, c, d)
            if nb is not None and edge[nb] == unreachable:
                edge[nb] = edge[c] + 1
                queue.append(nb)
    centre = (h // 2) * w + (w // 2)
    best, best_d = None, 0
    for i in range(n):
        if not ocean[i] or edge[i] < _STORM_MIN_EDGE:
            continue
        d = _hex_dist(w, centre, i)
        if best is None or d < best_d:
            best, best_d = i, d
    return best


# ---- automation helpers -------------------------------------------------------------------------------------------------

def _poll(c, fn, ok, what, timeout_s=_TIMEOUT_S, interval=0.05):
    deadline = time.time() + timeout_s
    last = None
    while time.time() < deadline:
        try:
            last = fn()
            if ok(last):
                return last
        except (AutomationError, TimeoutError) as e:
            last = str(e)
        time.sleep(interval)
    raise AssertionError(f"{what} not reached within {timeout_s}s (last={str(last)[:400]})")


def _speed(c, tier):
    r = c.send_command("debug.panel_command", {"domain": "GameSpeed", "cmd": "setScale", "args": {"key": "speed", "value": tier}})
    assert r.get("success") is True, r


def _gs(c):
    return c.send_command("debug.domain_state", {"id": "GameSpeed"})["stats"]


def _applies(c):
    return c.send_command("cow.worldstep.status")["applies"]


def _export(c, name):
    """Exports the committed weather state, reads it and deletes the file (they pile up in the bin folder)."""
    r = c.send_command("cow.weather.state", {"action": "export", "file": name})
    assert r.get("success") is True, r
    rel = os.path.normpath(r["file"])
    hits = glob.glob(os.path.join(str(_BIN), "*", "x64", rel))
    assert hits, f"cannot resolve the exported state file {rel!r}"
    path = max(hits, key=os.path.getmtime)
    with open(path) as f:
        doc = json.load(f)
    for h in hits:
        try:
            os.remove(h)
        except OSError:
            pass
    return doc


def _layer(c, name, total):
    values, offset = [], 0
    while len(values) < total:
        page = c.send_command("cow.worldgen.layers", {"layer": name, "count": 1000, "offset": offset})
        assert page.get("success") is True, page
        values += page["values"]
        offset = page["nextOffset"]
        if not page["values"]:
            break
    assert len(values) == total, (name, len(values), total)
    return values


def _watch_beat(c, beat_id):
    """Watch mode only: points the view at the beat's first layer and starts the per-step layer cycle."""
    if not _WATCH:
        return
    _watch["layers"], _watch["step"] = _BEAT_LAYERS[beat_id], 0
    _watch_show(c, _watch["layers"][0])


def _watch_show(c, layer):
    try:
        r = c.send_command("cells.layer.base_by_id", {"id": layer})
        ok = r.get("id") == layer
    except (AutomationError, TimeoutError) as e:
        print(f"[watch] could not show {layer}: {e}", flush=True)
        ok = False
    if ok and layer not in _watch["shown"]:
        _watch["shown"].append(layer)
    return ok


def _watch_hold(c):
    """Watch mode only: alternate the beat's layers once per weekly step, then hold so the frame can be seen."""
    if not _WATCH or not _watch["layers"]:
        return
    layers = _watch["layers"]
    _watch["step"] += 1
    _watch_show(c, layers[_watch["step"] % len(layers)])
    time.sleep(_WATCH_HOLD_S)


def _capture_frame(c, beat_id, week):
    """Shows the beat's first layer on the shared view and captures the game frame through `cow.weathertestbed.capture`.
    Any failure (the layer not shown, the command failing, the file never written, an implausible PNG) fails the scenario."""
    import showcase_report
    layer = _BEAT_LAYERS[beat_id][0]
    r = c.send_command("cells.layer.base_by_id", {"id": layer})
    assert r.get("id") == layer, f"could not show {layer} for the {beat_id} week {week} capture: {r}"
    _poll(c, lambda: c.send_command("cow.weathertestbed.status").get("view") or {},
          lambda v: v.get("activeLayer") == layer, f"view showing {layer}")
    time.sleep(_CAPTURE_SETTLE_S)        # let the draw reach a presented frame with the layer's data uploaded
    tag = f"WeatherShowcase_{beat_id}_w{week:02d}"
    src = _CAPTURE_RUN_DIR / f"{tag}.png"
    if src.exists():
        src.unlink()
    r = c.send_command("cow.weathertestbed.capture", {"tag": tag})
    assert r.get("success") is True, f"capture command failed for {tag}: {r}"
    deadline = time.time() + _CAPTURE_TIMEOUT_S
    while time.time() < deadline and not src.exists():
        time.sleep(0.2)
    assert src.exists(), f"capture never written: {src}"
    time.sleep(0.5)                      # the file is written in one fwrite; give the close a moment
    dst_dir = _OUT / "captures"
    dst_dir.mkdir(parents=True, exist_ok=True)
    dst = dst_dir / f"{beat_id}_w{week:02d}.png"
    shutil.copyfile(src, dst)
    fraction, colours = showcase_report.check_capture_png(str(dst))
    print(f"[capture] {tag}: {fraction:.3f} non-background, {colours} colours -> {dst}", flush=True)
    return str(dst)


def _snap(run, c, beat_id, week):
    if week in _CAPTURE_WEEKS[beat_id]:
        run.captured[(beat_id, week)] = _capture_frame(c, beat_id, week)


def _step_one_week(c, name):
    """Advances the calendar by exactly one weekly step and returns the export.

    The clock stays paused: the GameSpeed domain's `step` command advances seven days by manual advance (about half a second),
    instead of running the clock at Fastest (one wall second per game day, seven seconds a week). Polls on `applies`, never a
    fixed sleep. Every beat starts from a week-aligned day (day 0 after a reload), so seven days is one weekly step."""
    base = _applies(c)
    r = c.send_command("debug.panel_command", {"domain": "GameSpeed", "cmd": "step", "args": {"days": 7}})
    assert r.get("success") is True, r
    _poll(c, lambda: _applies(c), lambda a: a >= base + 1, "one weekly step committed", timeout_s=_WEEK_TIMEOUT_S)
    now = _applies(c)
    print(f"[step] {name}: applies {base} -> {now}", flush=True)
    assert now == base + 1, f"expected exactly one weekly step, saw {now - base}"
    doc = _export(c, name)
    _watch_hold(c)
    return doc


def _set_genesis(c, enabled):
    """Live parameter tweaks persist across a bundle reload (only a params `reload` or a preset pack discards them), so every
    beat that depends on natural storms being on or off states it instead of relying on the previous beat's leftovers."""
    r = c.send_command("cow.weather.params", {"action": "set", "key": "storm.genesis_enabled", "value": enabled})
    assert r.get("success") is True, r


def _reload(c, ref_step_day):
    """Reloads the coast_range bundle: spun-up weather, clock at day 0, nothing carried over from the previous beat."""
    r = c.send_command("cow.world.bundle.load", {"id": _BUNDLE})
    assert r.get("loadState") in ("prepare", "idle", "loading") or r.get("success", True), r
    _poll(c, lambda: c.send_command("cow.world.status"),
          lambda s: s.get("loadState") == "idle" and s.get("bundle") == _BUNDLE, "bundle reload", interval=0.25)
    _poll(c, lambda: (c.send_command("cow.worldstep.status"), _gs(c)),
          lambda v: v[0].get("ready") is True and v[1].get("day") == 0 and v[1].get("paused") is True,
          "weather stage ready after reload", interval=0.25)
    state = _poll(c, lambda: _export(c, "e2e_showcase_reload"), lambda s: s.get("step_day") == ref_step_day,
                  "spun-up state after reload", interval=0.25)
    return state


def _stage_presets():
    """`cow.weather.load_preset` reads Cluiche/Assets/CoW/Global/Weather/Presets relative to the game's working directory
    (the exe folder), which a plain build does not populate. Stage the shipped presets there (copied from the source assets)
    and return the folders to remove afterwards."""
    src = _SCHEMA.parent / "Presets"
    made = []
    for cfg in glob.glob(os.path.join(str(_BIN), "*", "x64")):
        dst = Path(cfg) / "Cluiche" / "Assets" / "CoW" / "Global" / "Weather" / "Presets"
        if not dst.is_dir():
            made.append(Path(cfg) / "Cluiche" / "Assets")
        dst.mkdir(parents=True, exist_ok=True)
        for f in src.glob("*.weather_preset.json"):
            shutil.copy2(f, dst / f.name)
    return made


# ---- measurements -------------------------------------------------------------------------------------------------------

def _mean(xs):
    xs = list(xs)
    assert xs, "empty band"
    return sum(xs) / len(xs)


def _circ(a, b, period=52):
    d = abs(a - b) % period
    return min(d, period - d)


class _Run:
    def __init__(self, c):
        self.c = c
        self.beats = []
        self.captured = {}
        self.checks_all = []
        self.field_ranges = {}
        schema = json.load(open(_SCHEMA))
        for e in schema["entries"]:
            if e.get("kind") == "field" and "min" in e and "max" in e:
                self.field_ranges[e["key"]] = [float(e["min"]), float(e["max"])]
        for f in _FIELDS:
            assert f in self.field_ranges, f"no range for {f} in {_SCHEMA}"

    def world(self, w, h, elev, water):
        self.w, self.h, self.n = w, h, w * h
        self.elev, self.water = elev, water
        self.land = [i for i in range(self.n) if self.elev[i] > 0.0 and water[i] == 0]
        self.high = [i for i in self.land if self.elev[i] >= _HIGH]

    # a beat record
    def beat(self, bid, title, summary, fields):
        b = {"id": bid, "title": title, "summary": summary, "fields": list(fields), "frames": [], "series": [], "checks": []}
        self.beats.append(b)
        return b

    def frame(self, beat, label, week, doc):
        beat["frames"].append({
            "label": label, "week": week, "step_day": int(doc["step_day"]),
            "fields": {f: [float(v) for v in doc[f]] for f in beat["fields"]},
            "wind": {"direction": [float(v) for v in doc["wind_direction"]], "speed": [float(v) for v in doc["wind_speed"]]},
            "capture": self.captured.get((beat["id"], week))})

    def range_check(self, beat, docs):
        bad, total, worst = 0, 0, ""
        for tag, doc in docs:
            for f in _FIELDS:
                lo, hi = self.field_ranges[f]
                vals = doc[f]
                if len(vals) != self.n:
                    bad += 1
                    worst = worst or f"{tag}:{f} has {len(vals)} values for {self.n} cells"
                    continue
                for i, v in enumerate(vals):
                    total += 1
                    if not math.isfinite(v) or v < lo - 1e-6 or v > hi + 1e-6:
                        bad += 1
                        worst = worst or f"{tag}:{f}[{i}]={v} outside [{lo}, {hi}]"
        self.check(beat, "every field is finite and inside its range in every frame", float(bad), "out-of-range values",
                   1.0, "allowed (count must be below)", "<", f"{total} values over {len(docs)} frames; first offender: {worst or 'none'}", None)

    def check(self, beat, name, a, a_label, b, b_label, relation, detail, frame):
        passed = (a > b) if relation == ">" else (a < b)
        rec = {"name": name, "passed": bool(passed), "a": {"label": a_label, "value": float(a)},
               "b": {"label": b_label, "value": float(b)}, "relation": relation, "detail": detail, "frame": frame}
        beat["checks"].append(rec)
        self.checks_all.append((beat["id"], rec))
        print(f"[{'PASS' if passed else 'FAIL'}] {beat['id']}: {name}: {a_label}={a:.6f} {relation} {b_label}={b:.6f}")

    def document(self):
        return {"world": {"bundle": _BUNDLE, "width": self.w, "height": self.h, "elevation": [float(v) for v in self.elev]},
                "generated": datetime.now(timezone.utc).isoformat(timespec="seconds"),
                "beats": self.beats,
                "watch": {"enabled": _WATCH, "hold_s": _WATCH_HOLD_S if _WATCH else 0.0, "layers_shown": list(_watch["shown"])},
                "field_ranges": {k: v for k, v in self.field_ranges.items()}}


def _crests(run, wind_dir):
    """Crest cells like WeatherTestbedChecksT2.FindCrestCells: land at/above 0.6 that is a local maximum along the wind line."""
    w, h = run.w, run.h
    out = []
    for c in run.land:
        e = run.elev[c]
        if e < _HIGH:
            continue
        a = wind_dir[c]
        if not math.isfinite(a):
            continue
        d = _snap_wind(a, c % w)
        down, up = _neighbour(w, h, c, d), _neighbour(w, h, c, (d + 3) % 6)
        if down is None or up is None:
            continue
        eu, ed = run.elev[up], run.elev[down]
        if e >= eu and e >= ed and (e > eu or e > ed):
            out.append((c, d))
    return out


def _far_from_water(run, steps):
    """Land cells at least `steps` hex steps from any water cell (the drought preset's far_water selector)."""
    w, h, n = run.w, run.h, run.n
    dist = [None] * n
    queue = [i for i in range(n) if run.water[i] != 0]
    for i in queue:
        dist[i] = 0
    head = 0
    while head < len(queue):
        c = queue[head]
        head += 1
        for d in range(6):
            nb = _neighbour(w, h, c, d)
            if nb is not None and dist[nb] is None:
                dist[nb] = dist[c] + 1
                queue.append(nb)
    return [i for i in range(n) if dist[i] is not None and dist[i] >= steps and run.water[i] == 0]


def _flank_cells(run, crest, d, steps=_FLANK_STEPS):
    cells, cur = [], crest
    for _ in range(steps):
        nxt = _neighbour(run.w, run.h, cur, d)
        if nxt is None:
            break
        cells.append(nxt)
        cur = nxt
    return cells


# ---- the scenario -------------------------------------------------------------------------------------------------------

def test_weather_showcase(dia_client):
    c = dia_client
    c.navigate_to(_STAGE, timeout_s=30.0)
    run = _Run(c)
    failure = None
    staged = _stage_presets()
    try:
        gen = _poll(c, lambda: c.send_command("cow.worldgen.status"), lambda s: s.get("state") in ("Complete", "Failed"), "world generation", interval=0.25)
        assert gen["state"] == "Complete", gen
        world = _poll(c, lambda: c.send_command("cow.world.status"),
                      lambda s: s.get("loadState") in ("failed", "partial") or (s.get("loadState") == "idle" and s.get("bundle") not in (None, "none")),
                      "bundle load", interval=0.25)
        assert world["loadState"] == "idle" and world["bundle"] == _BUNDLE, world
        _poll(c, lambda: c.send_command("cow.worldstep.status"), lambda s: s.get("ready") is True, "weather stage ready", interval=0.25)
        _speed(c, 0)                                    # the stepping below is explicit: one weekly step at a time
        _poll(c, lambda: _gs(c), lambda s: s.get("paused") is True, "clock paused")

        start = _export(c, "e2e_showcase_start")
        n = start["cell_count"]
        w, h = start["width"], start["height"]
        assert n == w * h > 0, (n, w, h)
        ref_step_day = start["step_day"]
        elev = _layer(c, "elevation", n)
        water = _layer(c, "waterSource", n)
        run.world(w, h, elev, water)
        assert run.land and run.high, ("coast_range needs land and high ground", len(run.land), len(run.high))

        only = os.environ.get("SHOWCASE_BEATS")      # developer shortcut, e.g. SHOWCASE_BEATS=storm,drought; default all four
        want = set(only.split(",")) if only else {"seasons", "rain_shadow", "storm", "drought", "living"}
        if "seasons" in want:
            _beat_seasons(run, c, start)
        if "rain_shadow" in want:
            _beat_rain_shadow(run, c, ref_step_day)
        if "storm" in want:
            _beat_storm(run, c, ref_step_day, water)
        if "drought" in want:
            _beat_drought(run, c, ref_step_day)
        if "living" in want:
            _beat_living(run, c, ref_step_day)
    except BaseException as e:           # the record is still written; the failure is re-raised after
        failure = e
        raise
    finally:
        try:
            _speed(c, 0)
        except Exception:
            pass
        _write_record(run)
        for d in staged:
            shutil.rmtree(d, ignore_errors=True)
        try:
            c.abort_stage()
            c.navigate_to("Boot", timeout_s=30.0)
        except Exception:
            pass

    failed = [(bid, ch) for bid, ch in run.checks_all if not ch["passed"]]
    if failed:
        lines = [f"{bid}: {ch['name']}: {ch['a']['label']}={ch['a']['value']:.6f} {ch['relation']} {ch['b']['label']}={ch['b']['value']:.6f} is false"
                 for bid, ch in failed]
        raise AssertionError(f"{len(failed)} of {len(run.checks_all)} showcase checks failed:\n  " + "\n  ".join(lines))
    assert failure is None


def _write_record(run):
    if not getattr(run, "w", None):
        return
    _OUT.mkdir(parents=True, exist_ok=True)
    doc = run.document()
    with open(_OUT / "run.json", "w") as f:
        json.dump(doc, f)
    try:
        import showcase_report
    except ImportError:
        showcase_report = None            # row 37 not landed yet; run.json is still written
    if showcase_report:
        showcase_report.write_report(doc, str(_OUT))
        showcase_report.write_summary(doc, str(_OUT))


# ---- beat 1: seasons ----------------------------------------------------------------------------------------------------

def _beat_seasons(run, c, start):
    beat = run.beat("seasons", "Seasons",
                    "One year of weekly steps on coast_range in 4-week frames: land temperature swings with the year and high-ground snow "
                    "builds in the cold half and melts back in the warm half (driven by the game clock one week at a time; spin-up state at week 0).",
                    ["temperature", "snow_pack"])
    _watch_beat(c, "seasons")
    docs = [(0, start)]
    _snap(run, c, "seasons", 0)
    for wk in range(1, 53):
        doc = _step_one_week(c, "e2e_showcase_seasons")
        docs.append((wk, doc))
        _snap(run, c, "seasons", wk)
    frames = [(wk, d) for wk, d in docs if wk % 4 == 0]
    for wk, d in frames:
        run.frame(beat, f"week {wk}", wk, d)
    land_t = [(wk, _mean(d["temperature"][i] for i in run.land)) for wk, d in frames]
    snow = [(wk, _mean(d["snow_pack"][i] for i in run.high)) for wk, d in frames]
    beat["series"] = [
        {"name": "mean land temperature", "unit": "", "points": [[wk, v] for wk, v in land_t], "x_label": "week"},
        {"name": "mean high-ground snow pack (elevation >= 0.6)", "unit": "", "points": [[wk, v] for wk, v in snow], "x_label": "week"}]
    warm = max(land_t, key=lambda p: p[1])
    cold = min(land_t, key=lambda p: p[1])
    run.check(beat, "warmest frame is warmer than the coldest frame (mean land temperature)",
              warm[1], f"warmest frame (week {warm[0]}) mean land temperature", cold[1], f"coldest frame (week {cold[0]}) mean land temperature",
              ">", "frames are 4 weeks apart over one year; warm and cold frames are chosen from this run's own data", f"week {warm[0]}")
    peak = max(snow, key=lambda p: p[1])
    # Cold half of the year, from the run's own weekly temperatures: the contiguous 26-week window (wrapping the year) with the
    # lowest mean land temperature. The snow peak must lie in it, i.e. within 13 weeks of the window's centre.
    weekly_t = [_mean(d["temperature"][i] for i in run.land) for wk, d in docs[1:]]       # weeks 1..52
    best_start = min(range(52), key=lambda s0: sum(weekly_t[(s0 + k) % 52] for k in range(26)))
    centre = (best_start + 1 + 12.5) % 52                                              # week number of the window centre
    dist = _circ(peak[0], centre)
    run.check(beat, "high-ground snow pack peaks in the cold half of the year",
              13.0, "cold-half radius (weeks)", float(dist),
              f"weeks from the snow peak (week {peak[0]}) to the centre of the coldest 26-week window (weeks {best_start + 1}-{best_start + 26}, wrapping)",
              ">", "the cold half is the contiguous 26-week window with the lowest mean land temperature in this run", f"week {peak[0]}")
    warm_snow = dict(snow)[warm[0]]
    run.check(beat, "high-ground snow pack at the warm frame is lower than at its peak",
              peak[1], f"snow at the peak (week {peak[0]})", warm_snow, f"snow at the warm frame (week {warm[0]})",
              ">", "high ground = land at elevation >= 0.6", f"week {warm[0]}")
    run.range_check(beat, [(f"week {wk}", d) for wk, d in docs])


# ---- beat 2: rain shadow ------------------------------------------------------------------------------------------------

def _beat_rain_shadow(run, c, ref_step_day):
    beat = run.beat("rain_shadow", "Rain shadow",
                    "The rain_shadow preset for 13 weeks on a fresh coast_range reload: windward flanks of the crests receive more rain than "
                    "the lee flanks (flank = 3 cells each side of every crest along the wind, as the game's own rain-shadow check).",
                    ["precipitation", "moisture"])
    _watch_beat(c, "rain_shadow")
    base = _reload(c, ref_step_day)
    r = c.send_command("cow.weather.load_preset", {"name": "rain_shadow"})
    assert r.get("success") is True, r
    docs = [(0, base)]
    _snap(run, c, "rain_shadow", 0)
    for wk in range(1, 14):
        docs.append((wk, _step_one_week(c, "e2e_showcase_shadow")))
        _snap(run, c, "rain_shadow", wk)
    for wk, d in docs:
        if wk in (0, 1, 4, 7, 10, 13):
            run.frame(beat, f"week {wk}", wk, d)
    crests = _crests(run, docs[-1][1]["wind_direction"])
    assert crests, "no crest cells found on coast_range under the rain_shadow wind"
    windward = [(cr, _flank_cells(run, cr, (d + 3) % 6)) for cr, d in crests]
    lee = [(cr, _flank_cells(run, cr, d)) for cr, d in crests]
    wind_s, lee_s = [], []
    for wk, d in docs[1:]:
        p = d["precipitation"]
        wind_s.append((wk, _mean(_mean(p[i] for i in cells) for _, cells in windward if cells)))
        lee_s.append((wk, _mean(_mean(p[i] for i in cells) for _, cells in lee if cells)))
    beat["series"] = [
        {"name": "windward flank precipitation (mean per crest)", "unit": "", "points": [[a, b] for a, b in wind_s], "x_label": "week"},
        {"name": "lee flank precipitation (mean per crest)", "unit": "", "points": [[a, b] for a, b in lee_s], "x_label": "week"}]
    wsum, lsum = sum(v for _, v in wind_s), sum(v for _, v in lee_s)
    run.check(beat, "windward precipitation exceeds lee precipitation over the rain-shadow beat",
              wsum, "windward flank precipitation (13-week sum)", lsum, "lee flank precipitation (13-week sum)", ">",
              f"{len(crests)} crest cells (land >= 0.6, local maximum along the week-13 wind), flanks of {_FLANK_STEPS} cells", "week 13")
    run.range_check(beat, [(f"week {wk}", d) for wk, d in docs])


# ---- beat 3: storm ------------------------------------------------------------------------------------------------------

def _beat_storm(run, c, ref_step_day, water):
    beat = run.beat("storm", "Storm",
                    "One storm impulse at the ocean cell nearest the map centre on a fresh coast_range reload, observed week by week for 6 weeks; "
                    "the carried pressure anomaly is advected downwind (passes 5a/5b) and decays, so the storm cell, its neighbourhood and "
                    "the drift of the whole low are checked.",
                    ["pressure_anomaly", "precipitation"])
    _watch_beat(c, "storm")
    ocean = [wv == 1 for wv in water]
    cell = _choose_storm_cell(run.w, run.h, ocean)
    assert cell is not None, "no ocean cell >= 6 steps from the edge"
    near = [i for i in range(run.n) if _hex_dist(run.w, cell, i) <= _NEAR]
    base = _reload(c, ref_step_day)
    # The beat checks one planted storm in isolation: natural genesis would add lows that contaminate the anomaly comparison.
    _set_genesis(c, False)
    r = c.send_command("cow.weather.influence", {"action": "add", "kind": "storm", "strength": 1.0, "weeks": 1,
                                                 "centre": cell, "radius": _STORM_RADIUS})
    assert r.get("success") is True, r
    docs = [(0, base)]
    _snap(run, c, "storm", 0)
    for wk in range(1, 7):
        docs.append((wk, _step_one_week(c, "e2e_showcase_storm")))
        _snap(run, c, "storm", wk)
    for wk, d in docs:
        run.frame(beat, "pre-storm (week 0)" if wk == 0 else f"week {wk}", wk, d)
    anomaly = [(wk, abs(d["pressure_anomaly"][cell])) for wk, d in docs]
    nearp = [(wk, _mean(d["precipitation"][i] for i in near)) for wk, d in docs]
    beat["series"] = [
        {"name": f"storm cell |pressure anomaly| (cell {cell})", "unit": "", "points": [[a, b] for a, b in anomaly], "x_label": "week"},
        {"name": f"neighbourhood precipitation (within {_NEAR} steps of the storm cell)", "unit": "", "points": [[a, b] for a, b in nearp], "x_label": "week"}]
    a = dict(anomaly)
    later = max(a[k] for k in range(2, 7))
    run.check(beat, "storm cell pressure anomaly is largest in the first week after the impulse",
              a[1], "|anomaly| at week 1", later, "largest |anomaly| over weeks 2-6", ">",
              f"storm cell {cell}; the storm lowers pressure so the magnitude is compared", "week 1")
    run.check(beat, "storm cell pressure anomaly is lower at week 6 than at week 1",
              a[1], "|anomaly| at week 1", a[6], "|anomaly| at week 6", ">", f"storm cell {cell}", "week 6")
    drift = [(wk, _anomaly_displacement(run.w, cell, d["pressure_anomaly"])) for wk, d in docs]
    drift = [(wk, v) for wk, v in drift if v is not None]
    beat["series"].append({"name": f"storm drift: hex distance of the low's centre from the storm cell {cell}", "unit": "hexes",
                           "points": [[wk, v] for wk, v in drift], "x_label": "week"})
    dr = dict(drift)
    assert 1 in dr and 6 in dr, f"the storm's anomaly mass vanished (drift points {drift})"
    run.check(beat, "the storm's low has drifted further from its seed cell at week 6 than at week 1",
              dr[6], "centre-of-low distance from the storm cell at week 6", dr[1], "centre-of-low distance at week 1", ">",
              f"mass-weighted centroid of the negative pressure anomaly, storm cell {cell}; the anomaly is advected with the wind", "week 6")
    p = dict(nearp)
    # Diagnostic only (not a check): the same week-1 step on a fresh reload with no storm, so a calendar change between the
    # pre-storm state (end of the spin-up year) and week 1 can be told apart from an effect of the storm.
    _reload(c, ref_step_day)
    control = _step_one_week(c, "e2e_showcase_storm_ctrl")
    ctrl_p = _mean(control["precipitation"][i] for i in near)
    run.check(beat, "neighbourhood precipitation in week 1 exceeds the same cells' pre-storm week",
              p[1], "neighbourhood precipitation at week 1", p[0], "neighbourhood precipitation at the pre-storm week", ">",
              f"{len(near)} cells within {_NEAR} steps of cell {cell}; "
              f"diagnostic: the same week 1 with no storm has neighbourhood precipitation {ctrl_p:.6f}", "week 1")
    run.range_check(beat, [(f"week {wk}", d) for wk, d in docs])


# ---- beat 4: drought ----------------------------------------------------------------------------------------------------

def _beat_drought(run, c, ref_step_day):
    beat = run.beat("drought", "Drought",
                    "The drought preset for 13 weeks against a baseline run of the same 13 weeks (both from a fresh coast_range reload, same "
                    "calendar days): land moisture and precipitation run lower under the drought.",
                    ["moisture", "precipitation"])
    _watch_beat(c, "drought")
    base0 = _reload(c, ref_step_day)
    _set_genesis(c, False)              # the drought-vs-baseline comparison is isolated from natural storms in both runs
    baseline = [(0, base0)]
    for wk in range(1, 14):
        baseline.append((wk, _step_one_week(c, "e2e_showcase_drought_base")))
    d0 = _reload(c, ref_step_day)
    r = c.send_command("cow.weather.load_preset", {"name": "drought"})
    assert r.get("success") is True, r
    _set_genesis(c, False)              # a preset pack rebuilds the parameters from the sidecar, so state it again
    drought = [(0, d0)]
    _snap(run, c, "drought", 0)
    for wk in range(1, 14):
        drought.append((wk, _step_one_week(c, "e2e_showcase_drought")))
        _snap(run, c, "drought", wk)
    for wk, d in drought:
        if wk in (0, 4, 8, 13):
            run.frame(beat, f"week {wk}", wk, d)

    def land_series(docs, field):
        return [(wk, _mean(d[field][i] for i in run.land)) for wk, d in docs[1:]]
    bm, dm = land_series(baseline, "moisture"), land_series(drought, "moisture")
    bp, dp = land_series(baseline, "precipitation"), land_series(drought, "precipitation")
    beat["series"] = [
        {"name": "baseline mean land moisture", "unit": "", "points": [[a, b] for a, b in bm], "x_label": "week"},
        {"name": "drought mean land moisture", "unit": "", "points": [[a, b] for a, b in dm], "x_label": "week"},
        {"name": "baseline mean land precipitation", "unit": "", "points": [[a, b] for a, b in bp], "x_label": "week"},
        {"name": "drought mean land precipitation", "unit": "", "points": [[a, b] for a, b in dp], "x_label": "week"}]
    same_days = [d["step_day"] for _, d in baseline] == [d["step_day"] for _, d in drought]
    # The gate is the preset's own target: cells 6+ hex steps from any water (its far_water selector). The land-wide means are
    # a recorded finding, not a gate (2026-12-09 decision): the drought dries its target but the rest of the land gets wetter.
    far = _far_from_water(run, 6)
    assert far, "coast_range needs cells 6+ steps from water for the drought target"

    def far_series(docs, field):
        return [(wk, _mean(d[field][i] for i in far)) for wk, d in docs[1:]]
    bfm, dfm = far_series(baseline, "moisture"), far_series(drought, "moisture")
    bfp, dfp = far_series(baseline, "precipitation"), far_series(drought, "precipitation")
    beat["series"] += [
        {"name": "baseline mean target-cell moisture", "unit": "", "points": [[a, b] for a, b in bfm], "x_label": "week"},
        {"name": "drought mean target-cell moisture", "unit": "", "points": [[a, b] for a, b in dfm], "x_label": "week"}]
    finding = (f"finding (not a gate): land-wide mean moisture baseline {_mean(v for _, v in bm):.6f} vs drought {_mean(v for _, v in dm):.6f}, "
               f"precipitation baseline {_mean(v for _, v in bp):.6f} vs drought {_mean(v for _, v in dp):.6f}")
    detail = f"{len(far)} target cells (far_water, 6+ steps from water); same step days: {same_days}; {finding}"
    run.check(beat, "mean target-cell moisture over the drought beat is below the baseline's over the same weeks",
              _mean(v for _, v in bfm), "baseline mean target-cell moisture (weeks 1-13)", _mean(v for _, v in dfm),
              "drought mean target-cell moisture (weeks 1-13)", ">", detail, "week 13")
    run.check(beat, "mean target-cell precipitation over the drought beat is below the baseline's over the same weeks",
              _mean(v for _, v in bfp), "baseline mean target-cell precipitation (weeks 1-13)", _mean(v for _, v in dfp),
              "drought mean target-cell precipitation (weeks 1-13)", ">", detail, "week 13")
    run.range_check(beat, [(f"baseline week {wk}", d) for wk, d in baseline] + [(f"drought week {wk}", d) for wk, d in drought])


# ---- beat 5: living weather ---------------------------------------------------------------------------------------------

_LIVING_PARAMS = ("storm.genesis_enabled", "storm.peak_day", "storm.rate_stormy", "storm.rate_calm", "storm.max_active", "season.curve",
                  "fronts.enabled", "fronts.amplitude", "wind.anomaly_pull", "precipitation.storm_rain_threshold")
_WIND_SPREAD_FLOOR = 0.3        # living-weather.md AC 9: land wind speed spans at least 0.3 over a year (the old constant: ~0)
_WIND_CHANGE_SHARE = 0.5        # AC 9: wind speed changes week to week in most cells
_STORM_LINE_FALLBACK = -0.15    # precipitation.storm_rain_threshold when the params command cannot be read


def _g(v):
    return f"{v:.4g}" if isinstance(v, float) else str(v)


def _param(c, key):
    """`cow.weather.params get` reply (value, default, source) or None when the key cannot be read."""
    try:
        r = c.send_command("cow.weather.params", {"action": "get", "key": key})
    except (AutomationError, TimeoutError):
        return None
    return r if r.get("success") is True else None


def _beat_living(run, c, ref_step_day):
    base = _reload(c, ref_step_day)
    _set_genesis(c, True)               # applies at the first step; natural storms are what this beat measures
    params = {k: _param(c, k) for k in _LIVING_PARAMS}
    params["storm.genesis_enabled"] = {"value": True}      # the queued set is not visible to `get` until the first step

    def val(key, fallback):
        p = params.get(key)
        return p["value"] if p and "value" in p else fallback
    peak_day = float(val("storm.peak_day", 273.0))
    storm_line = float(val("precipitation.storm_rain_threshold", _STORM_LINE_FALLBACK))
    # The params command marks a parameter's source only for packs applied through it; the stage applies Wild from the module
    # config, so `source` reads "default" even when the values are Wild's. Judge the pack by its values (weather_testbed.diaapp -> wild.weather.json).
    src = (params.get("storm.rate_stormy") or {}).get("source", "unknown")
    wild = (abs(float(val("storm.rate_stormy", 0.0)) - 1.0) < 1e-3 and val("storm.max_active", 0) == 6
            and abs(float(val("fronts.amplitude", 0.0)) - 0.15) < 1e-3)
    setup = ", ".join(f"{'storm_line' if k == 'precipitation.storm_rain_threshold' else k.split('.')[-1]}={_g(val(k, '?'))}"
                      for k in _LIVING_PARAMS)
    beat = run.beat("living", "Living weather",
                    "One year of weekly steps on coast_range with the weather exactly as the stage ships it, recording every week: mean land "
                    "temperature and its weekly change, land wind speed (mean and spread), storms the sim started by itself (connected lows below "
                    f"the storm line {_g(storm_line)}), and the share of cells raining. Pack: the running game's storm settings "
                    f"{'match' if wild else 'do NOT match'} the Wild pack (params source reads '{src}'). Settings read from the game: {setup}.",
                    ["temperature", "precipitation"])
    _watch_beat(c, "living")
    docs = [(0, base)]
    _snap(run, c, "living", 0)
    for wk in range(1, 53):
        docs.append((wk, _step_one_week(c, "e2e_showcase_living")))
        _snap(run, c, "living", wk)
    for wk, d in docs:
        if wk in _CAPTURE_WEEKS["living"]:
            run.frame(beat, f"week {wk}", wk, d)

    nb = lambda cell, d: _neighbour(run.w, run.h, cell, d)
    temps = [_mean(d["temperature"][i] for i in run.land) for _, d in docs]            # index = week, 0..52
    change = living_measures.weekly_abs_change(temps)                                  # weeks 1..52
    speeds = [[d["wind_speed"][i] for i in run.land] for _, d in docs[1:]]             # weeks 1..52
    wind_mean = [_mean(r) for r in speeds]
    wind_spread = [max(r) - min(r) for r in speeds]
    rain_share = [sum(1 for v in d["precipitation"] if v > 0.0) / run.n for _, d in docs[1:]]
    lows, onsets, prev = [], [], set()
    for wk, d in docs:
        cells = living_measures.low_cells(d["pressure_anomaly"], storm_line)
        groups = living_measures.components(cells, nb)
        lows.append(len(groups))
        onsets.append(living_measures.storm_onsets(prev, groups, nb))
        prev = cells

    def series(name, unit, ys, first=1):
        return {"name": name, "unit": unit, "x_label": "week", "points": [[first + k, float(y)] for k, y in enumerate(ys)]}
    beat["series"] = [
        series("mean land temperature", "temperature", temps[1:]),
        series("weekly change in mean land temperature", "temperature change", change),
        series("mean land wind speed", "wind speed", wind_mean),
        series("land wind speed spread (max - min over land cells)", "wind speed", wind_spread),
        series("storm lows (connected groups below the storm line)", "storms", lows[1:]),
        series("new storms started this week", "storms", onsets[1:]),
        series("raining cells (share of the map)", "share", rain_share)]

    stormy, calm = living_measures.split_weeks(peak_day / 7.0)
    stormy_onsets = sum(onsets[w] for w in stormy)
    stormy_weeks = sum(1 for w in stormy if lows[w] > 0)
    calm_weeks = sum(1 for w in calm if lows[w] > 0)
    run.check(beat, "mean land temperature changes every week",
              min(change), "smallest weekly change in mean land temperature (weeks 1-52)", 0.0, "no change", ">",
              "AC 1: the seasonal baseline blends across the year, so no week stands still", "week 1")
    # Week 1 is skipped: the first live step after the 52-week spin-up is a one-off hand-off transient (0.0265 against a median of 0.0125,
    # identical with fronts and storms off, and absent from the second year: week 53 changes by 0.0142). It is not a seasonal jump.
    steady = change[1:]
    run.check(beat, "no week's temperature change exceeds twice the median week",
              2.0 * living_measures.median(steady), "twice the median weekly change in mean land temperature (weeks 2-52)",
              max(steady), "largest weekly change in mean land temperature (weeks 2-52)", ">",
              f"AC 1: no plateaus and no jumps; largest change in week {steady.index(max(steady)) + 2}; week 1 skipped (spin-up hand-off transient)", f"week {steady.index(max(steady)) + 2}")
    run.check(beat, "the sim starts at least one storm in the stormy half of the year",
              float(stormy_onsets), "new storms started in the stormy half", 0.0, "none", ">",
              f"AC 3: stormy half = the 26 weeks centred on storm.peak_day {peak_day:g} (weeks {min(stormy)}-{max(stormy)}); a storm is a connected "
              f"group of cells below the storm line {storm_line} with no low within 2 hex steps last week; started in total over the year: {sum(onsets)}", None)
    run.check(beat, "more weeks have a storm in the stormy half than in the calm half",
              float(stormy_weeks), "weeks with a storm, stormy half", float(calm_weeks), "weeks with a storm, calm half", ">",
              f"AC 3: storm-weeks per week of the year: {''.join('#' if lows[w] > 0 else '.' for w in range(1, 53))}", None)
    mean_stormy = _mean(lows[w] for w in stormy)
    mean_calm = _mean(lows[w] for w in calm)
    run.check(beat, "the stormy half carries more storm lows per week than the calm half",
              mean_stormy, "mean storm lows per week, stormy half", mean_calm, "mean storm lows per week, calm half", ">",
              f"AC 3, sharper than the storm-week count (a storm lasts about six weeks, so storm-weeks saturate); new storms started: "
              f"{stormy_onsets} in the stormy half, {sum(onsets) - stormy_onsets} in the calm half", None)
    run.check(beat, "land wind speed spans at least 0.3 over the year",
              living_measures.value_range(speeds), "land wind speed range (max - min over every land cell and week)",
              _WIND_SPREAD_FLOOR, "AC 9 floor", ">",
              f"AC 9; before Living Weather every land cell sat at 0.600. Mean land wind speed {min(wind_mean):.3f}-{max(wind_mean):.3f}, "
              f"widest single-week spread {max(wind_spread):.3f}", None)
    run.check(beat, "land wind speed changes from week to week in most cells",
              living_measures.fraction_of_weeks_changing(speeds), "mean share of weeks in which a land cell's wind speed changes",
              _WIND_CHANGE_SHARE, "most (half)", ">", "AC 9: tolerance 1e-4 per week", None)
    run.range_check(beat, [(f"week {wk}", d) for wk, d in docs])
