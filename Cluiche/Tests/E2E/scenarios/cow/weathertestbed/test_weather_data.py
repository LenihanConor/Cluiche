"""CoW WeatherTestbed data check: the committed weather fields are finite and in range, the sea is wetter than the land, high
ground is colder than low ground, and the fields move once the clock runs. Verified from `cow.weather.state` exports and
worldgen layers (cell data), not pixels."""
import glob
import json
import math
import os
import time

from client import AutomationError

_STAGE = "WeatherTestbed"
_TIMEOUT_S = 90.0


def _poll(c, fn, ok, what):
    deadline = time.time() + _TIMEOUT_S
    last = None
    while time.time() < deadline:
        try:
            last = fn()
            if ok(last):
                return last
        except AutomationError as e:
            last = str(e)
        time.sleep(0.25)
    raise AssertionError(f"{what} not reached within {_TIMEOUT_S}s (last={str(last)[:400]})")


# ---- weather applied to a terrain, verified from cell data (not pixels) ---------------------------------------------

_FIELDS = ("moisture", "temperature", "pressure", "wind_direction", "wind_speed", "precipitation", "cloud_cover",
           "water_to_ground", "snow_pack", "pressure_anomaly")


def _export_state(c, name):
    """Exports the committed weather state and returns the parsed file (the path is relative to the app's working dir)."""
    r = c.send_command("cow.weather.state", {"action": "export", "file": name})
    assert r.get("success") is True, r
    rel = os.path.normpath(r["file"])
    hits = glob.glob(os.path.join("C:/GitHub/Cluiche/Cluiche/bin/CoW", "*", "x64", rel))
    assert hits, f"cannot resolve the exported state file {rel!r}"
    with open(max(hits, key=os.path.getmtime)) as f:
        return json.load(f)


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


def _mean(xs):
    xs = list(xs)
    assert xs, "empty band"
    return sum(xs) / len(xs)


def test_weather_is_applied_to_the_terrain(dia_client):
    """Every weather field is finite and in range, the sea is wetter than the land, high ground is colder than low
    ground, and after the clock runs the fields have moved (the weather is really being applied, not frozen)."""
    c = dia_client
    c.navigate_to(_STAGE, timeout_s=30.0)
    try:
        gen = _poll(c, lambda: c.send_command("cow.worldgen.status"), lambda s: s.get("state") in ("Complete", "Failed"), "world generation")
        assert gen["state"] == "Complete", gen
        # The stage's world is its configured bundle (coast_range), not a generated fallback.
        # cow.world.status reports a finished load as loadState "idle" with the loaded bundle id.
        world = _poll(c, lambda: c.send_command("cow.world.status"),
                      lambda s: s.get("loadState") in ("failed", "partial")
                      or (s.get("loadState") == "idle" and s.get("bundle") not in (None, "none")), "bundle load")
        assert world["loadState"] == "idle" and world["bundle"] == "coast_range", world
        _poll(c, lambda: c.send_command("cow.worldstep.status"), lambda s: s.get("ready") is True, "weather stage ready")

        a = _export_state(c, "e2e_weather_a")
        n = a["cell_count"]
        assert n == a["width"] * a["height"] > 0, (n, a["width"], a["height"])
        for f in _FIELDS:
            assert len(a[f]) == n, (f, len(a[f]), n)
            assert all(math.isfinite(v) for v in a[f]), f"{f} has a non-finite value"
        for f in ("moisture", "temperature", "pressure", "cloud_cover", "snow_pack", "wind_speed"):
            assert min(a[f]) >= -1e-6 and max(a[f]) <= 1.0 + 1e-6, (f, min(a[f]), max(a[f]))
        assert max(a["moisture"]) > 0.2 and max(a["temperature"]) > 0.2, "fields look unseeded"
        assert max(a["wind_speed"]) > 0.0, "no wind anywhere"
        print("fields ok:", {f: (round(min(a[f]), 3), round(_mean(a[f]), 3), round(max(a[f]), 3)) for f in _FIELDS})

        # Terrain classes from the world layers: the generator puts the sea at elevation 0.
        elev = _layer(c, "elevation", n)
        sea = [i for i in range(n) if elev[i] <= 0.0]
        land = [i for i in range(n) if elev[i] > 0.0]
        high = [i for i in land if elev[i] >= 0.6]
        low = [i for i in land if elev[i] < 0.3]
        assert sea and land, ("no sea or no land", len(sea), len(land))
        sea_m, land_m = _mean(a["moisture"][i] for i in sea), _mean(a["moisture"][i] for i in land)
        print(f"moisture sea {sea_m:.3f} land {land_m:.3f}")
        assert sea_m > land_m, (sea_m, land_m)                          # the sea is the moisture source
        if high and low:
            high_t, low_t = _mean(a["temperature"][i] for i in high), _mean(a["temperature"][i] for i in low)
            print(f"temperature high {high_t:.3f} low {low_t:.3f}")
            assert high_t < low_t, (high_t, low_t)                      # lapse rate

        # Run the clock and check the weather moves.
        base_applies = c.send_command("cow.worldstep.status")["applies"]
        c.send_command("debug.panel_command", {"domain": "GameSpeed", "cmd": "setScale", "args": {"key": "speed", "value": 4}})
        _poll(c, lambda: c.send_command("cow.worldstep.status")["applies"] - base_applies, lambda v: v >= 3, "three weekly steps")
        b = _export_state(c, "e2e_weather_b")
        changed = [f for f in _FIELDS if a[f] != b[f]]
        print("fields changed after 3 weeks:", changed)
        assert "temperature" in changed and "moisture" in changed, changed
        assert (b["step_day"] - a["step_day"]) % 364 >= 7, (a["step_day"], b["step_day"])   # the day counter wraps at the year
        assert all(math.isfinite(v) for f in _FIELDS for v in b[f]), "non-finite value after stepping"
    finally:
        c.abort_stage()
        c.navigate_to("Boot", timeout_s=30.0)
