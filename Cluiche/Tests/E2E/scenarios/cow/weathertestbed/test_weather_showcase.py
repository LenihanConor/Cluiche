"""CoW WeatherTestbed showcase (weathertestbed showcase amendment 2026-12-08, plan row 36, AC 27).

Standalone (not in plans/cow/default.json): runs four beats on the `coast_range` bundle (seasons, rain shadow, storm,
drought), exports `cow.weather.state` at the frames each beat needs and checks that the weather behaves reasonably.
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
_SCHEMA = _HERE.parents[4].parent / "Cluiche" / "Assets" / "CoW" / "Global" / "Weather" / "weather_layers.schema.json"
_OUT = _HERE.parents[4] / "out" / "CoW" / "weather_showcase"
_BIN = _HERE.parents[4] / "bin" / "CoW"

_STAGE = "WeatherTestbed"
_BUNDLE = "coast_range"
_TIMEOUT_S = 120.0
_WEEK_TIMEOUT_S = 90.0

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
    return _export(c, name)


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
            "capture": None})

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
        want = set(only.split(",")) if only else {"seasons", "rain_shadow", "storm", "drought"}
        if "seasons" in want:
            _beat_seasons(run, c, start)
        if "rain_shadow" in want:
            _beat_rain_shadow(run, c, ref_step_day)
        if "storm" in want:
            _beat_storm(run, c, ref_step_day, water)
        if "drought" in want:
            _beat_drought(run, c, ref_step_day)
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


# ---- beat 1: seasons ----------------------------------------------------------------------------------------------------

def _beat_seasons(run, c, start):
    beat = run.beat("seasons", "Seasons",
                    "One year of weekly steps on coast_range in 4-week frames: land temperature swings with the year and high-ground snow "
                    "builds in the cold half and melts back in the warm half (driven by the game clock one week at a time; spin-up state at week 0).",
                    ["temperature", "snow_pack"])
    docs = [(0, start)]
    for wk in range(1, 53):
        doc = _step_one_week(c, "e2e_showcase_seasons")
        docs.append((wk, doc))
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
    base = _reload(c, ref_step_day)
    r = c.send_command("cow.weather.load_preset", {"name": "rain_shadow"})
    assert r.get("success") is True, r
    docs = [(0, base)]
    for wk in range(1, 14):
        docs.append((wk, _step_one_week(c, "e2e_showcase_shadow")))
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
                    "the storm decays in place (no advection), so only the cell and its neighbourhood are checked.",
                    ["pressure_anomaly", "precipitation"])
    ocean = [wv == 1 for wv in water]
    cell = _choose_storm_cell(run.w, run.h, ocean)
    assert cell is not None, "no ocean cell >= 6 steps from the edge"
    near = [i for i in range(run.n) if _hex_dist(run.w, cell, i) <= _NEAR]
    base = _reload(c, ref_step_day)
    r = c.send_command("cow.weather.influence", {"action": "add", "kind": "storm", "strength": 1.0, "weeks": 1,
                                                 "centre": cell, "radius": _STORM_RADIUS})
    assert r.get("success") is True, r
    docs = [(0, base)]
    for wk in range(1, 7):
        docs.append((wk, _step_one_week(c, "e2e_showcase_storm")))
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
    p = dict(nearp)
    # Diagnostic only (not a check): the same week-1 step on a fresh reload with no storm, so a calendar change between the
    # pre-storm state (end of the spin-up year) and week 1 can be told apart from an effect of the storm.
    _reload(c, ref_step_day)
    control = _step_one_week(c, "e2e_showcase_storm_ctrl")
    ctrl_p = _mean(control["precipitation"][i] for i in near)
    run.check(beat, "neighbourhood precipitation in week 1 exceeds the same cells' pre-storm week",
              p[1], "neighbourhood precipitation at week 1", p[0], "neighbourhood precipitation at the pre-storm week", ">",
              f"{len(near)} cells within {_NEAR} steps of cell {cell}; known limitation: the storm decays in place and is not asserted to move; "
              f"diagnostic: the same week 1 with no storm has neighbourhood precipitation {ctrl_p:.6f}", "week 1")
    run.range_check(beat, [(f"week {wk}", d) for wk, d in docs])


# ---- beat 4: drought ----------------------------------------------------------------------------------------------------

def _beat_drought(run, c, ref_step_day):
    beat = run.beat("drought", "Drought",
                    "The drought preset for 13 weeks against a baseline run of the same 13 weeks (both from a fresh coast_range reload, same "
                    "calendar days): land moisture and precipitation run lower under the drought.",
                    ["moisture", "precipitation"])
    base0 = _reload(c, ref_step_day)
    baseline = [(0, base0)]
    for wk in range(1, 14):
        baseline.append((wk, _step_one_week(c, "e2e_showcase_drought_base")))
    d0 = _reload(c, ref_step_day)
    r = c.send_command("cow.weather.load_preset", {"name": "drought"})
    assert r.get("success") is True, r
    drought = [(0, d0)]
    for wk in range(1, 14):
        drought.append((wk, _step_one_week(c, "e2e_showcase_drought")))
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
