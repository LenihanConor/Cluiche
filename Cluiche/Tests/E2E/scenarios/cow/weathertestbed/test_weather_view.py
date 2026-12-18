"""CoW WeatherTestbed shared world view (stage-and-world plan row 39, roadmap W2).

The stage hosts the shared Draoi HexWorldView over the weather: the status reply carries a `view` block that is verified
here by data (active layer, layer list, overlays, look numbers, upload counters), not by looking at pixels. A frame capture is
saved for the user's eye with a coarse "something is drawn" check (the fraction of pixels that are not the dominant colour).
"""
import shutil
import struct
import time
import zlib
from pathlib import Path

import pytest

from client import AutomationError

_STAGE = "WeatherTestbed"
_TIMEOUT_S = 90.0
_WEATHER_LAYERS = 10


def _poll(c, fn, ok, what):
    deadline = time.time() + _TIMEOUT_S
    last = None
    while time.time() < deadline:
        try:
            last = fn()
            if ok(last):
                return last
        except AutomationError as e:
            last = str(e)   # sim-hosted commands register once the module has started
        time.sleep(0.25)
    raise AssertionError(f"{what} not reached within {_TIMEOUT_S}s (last={str(last)[:600]})")


def _view(c):
    return c.send_command("cow.weathertestbed.status").get("view") or {}


def _showing_weather(v):
    return v.get("built") is True and v.get("weatherReady") is True and str(v.get("activeLayer", "")).startswith("weather.")


def test_weather_testbed_hosts_the_shared_view_with_a_weather_layer(dia_client):
    c = dia_client
    c.navigate_to(_STAGE, timeout_s=30.0)
    try:
        v = _poll(c, lambda: _view(c), _showing_weather, "the view built and showing a weather layer")
        assert v["activeLayer"] == "weather.precipitation", v                       # the default weather layer

        weather = [l for l in v["layers"] if l["id"].startswith("weather.")]
        assert len(weather) == _WEATHER_LAYERS, v["layers"]
        assert all(l["enabled"] for l in weather), weather                          # ready weather: nothing greyed out
        assert any(l["id"] == "worldgen.relief" for l in v["layers"]), v["layers"]  # the terrain base under the weather
        assert v["terrainShade"] is True and abs(v["shadeStrength"] - 0.35) < 1e-3, v   # terrain under the layer at 0.35

        wind = [o for o in v["overlays"] if o["id"].endswith("wind")]
        assert len(wind) == 1 and wind[0]["enabled"] is True and wind[0]["available"] is True, v["overlays"]

        storms = [o for o in v["overlays"] if o["id"] == "weather.storms"]
        assert len(storms) == 1 and storms[0]["enabled"] is True, v["overlays"]     # storm markers listed and on by default
        sm = v["stormMarkers"]                                                      # look numbers came from weather_view.json
        assert abs(sm["minDepth"] - 0.15) < 1e-3 and abs(sm["ringScale"] - 1.6) < 1e-3 and abs(sm["ringMinScale"] - 0.8) < 1e-3, sm

        assert v["gridWidth"] > 1 and v["gridHeight"] > 1, v                        # a real world's grid, not the placeholder
        v = _poll(c, lambda: _view(c), lambda s: s.get("uploadCount", 0) >= 1, "the viewer uploaded layer data")
        assert v["readFailures"] == 0, v
    finally:
        c.abort_stage()
        c.navigate_to("Boot", timeout_s=30.0)


def _png_rgb_rows(path):
    """Minimal PNG reader (8-bit RGB/RGBA, non-interlaced): returns (width, height, bytes per pixel, list of rows)."""
    data = Path(path).read_bytes()
    assert data[:8] == b"\x89PNG\r\n\x1a\n", "not a PNG"
    pos, idat, width = 8, b"", 0
    while pos < len(data):
        n, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        if kind == b"IHDR":
            width, height, depth, ctype, _, _, interlace = struct.unpack(">IIBBBBB", body)
            assert depth == 8 and ctype in (2, 6) and interlace == 0, (depth, ctype, interlace)
            bpp = 3 if ctype == 2 else 4
        elif kind == b"IDAT":
            idat += body
        pos += 12 + n
    raw = zlib.decompress(idat)
    stride = width * bpp
    rows, prev = [], bytearray(stride)
    for y in range(height):
        f = raw[y * (stride + 1)]
        line = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            cc = prev[i - bpp] if i >= bpp else 0
            if f == 1:
                line[i] = (line[i] + a) & 255
            elif f == 2:
                line[i] = (line[i] + b) & 255
            elif f == 3:
                line[i] = (line[i] + ((a + b) >> 1)) & 255
            elif f == 4:
                p = a + b - cc
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - cc)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else cc)
                line[i] = (line[i] + pr) & 255
        rows.append(line)
        prev = line
    return width, height, bpp, rows


def _non_background_fraction(path):
    width, height, bpp, rows = _png_rgb_rows(path)
    counts = {}
    for y in range(0, height, 2):
        row = rows[y]
        for x in range(0, width, 2):
            px = bytes(row[x * bpp:x * bpp + 3])
            counts[px] = counts.get(px, 0) + 1
    total = sum(counts.values())
    return 1.0 - max(counts.values()) / total, len(counts)


def test_weather_testbed_view_draws_something_and_saves_a_frame(dia_client, request):
    """The frame is for the user's eye; the only assertions are that it exists and is not one flat colour."""
    c = dia_client
    root = Path(request.config._dia_repo_root)
    run_dir = root / "Cluiche" / "out" / "CoW" / "captures" / "run"
    out_dir = root / "Cluiche" / "out" / "CoW" / "screenshots" / "weathertestbed"
    out_dir.mkdir(parents=True, exist_ok=True)
    c.navigate_to(_STAGE, timeout_s=30.0)
    try:
        _poll(c, lambda: _view(c), _showing_weather, "the view built and showing a weather layer")
        _poll(c, lambda: _view(c), lambda s: s.get("uploadCount", 0) >= 1, "the viewer uploaded layer data")
        time.sleep(2.0)   # let the draw reach a presented frame
        tag = "WeatherView_precipitation"
        src = run_dir / f"{tag}.png"
        if src.exists():
            src.unlink()
        r = c.send_command("cow.weathertestbed.capture", {"tag": tag})
        assert r.get("success") is True, r
        deadline = time.time() + 30.0
        while time.time() < deadline and not src.exists():
            time.sleep(0.2)
        assert src.exists(), f"capture never written: {src}"
        time.sleep(0.5)
        dst = out_dir / "precipitation.png"
        shutil.copyfile(src, dst)
        fraction, colours = _non_background_fraction(dst)
        print(f"frame {dst}: {fraction:.3f} of sampled pixels differ from the dominant colour, {colours} distinct colours")
        assert fraction > 0.10 and colours > 8, (fraction, colours)
    finally:
        c.abort_stage()
        c.navigate_to("Boot", timeout_s=30.0)
