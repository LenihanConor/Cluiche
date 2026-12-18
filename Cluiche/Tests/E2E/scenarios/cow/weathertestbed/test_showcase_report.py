"""Unit tests for showcase_report (pure Python, no game, no dia_client fixture)."""
import math
import os
import random
import re
import struct
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import showcase_report as sr  # noqa: E402


def tiny_png(path):
    def chunk(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    raw = b"\x00\xff\x00\x00"  # one red RGB pixel
    data = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 1, 1, 8, 2, 0, 0, 0)) \
        + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(data)


def make_run(w, h, tag="a", capture=None, frames=13, seed=1):
    rnd = random.Random(seed)
    n = w * h
    elev = [(-1.0 if (i % w) < 2 else 0.2 + rnd.random()) for i in range(n)]
    fieldnames = ["temperature", "snow_pack", "pressure_anomaly", "precipitation"]
    beats = []
    for bi, bid in enumerate(["seasons", "rain_shadow", "storm", "drought"]):
        fields = fieldnames[bi % 2::2][:2]
        frs = []
        for k in range(frames):
            fd = {f: [(rnd.random() * 2 - 1) if f.endswith("_anomaly") else rnd.random() for _ in range(n)] for f in fields}
            wind = {"direction": [rnd.random() * 2 * math.pi for _ in range(n)], "speed": [rnd.random() for _ in range(n)]} if k % 2 == 0 else None
            frs.append({"label": "week %d" % (k * 4), "week": k * 4, "step_day": k * 28, "fields": fd, "wind": wind,
                        "capture": capture if (bi == 0 and k == 0) else None})
        beats.append({
            "id": bid, "title": "Title " + bid, "summary": "summary " + tag, "fields": fields, "frames": frs,
            "series": [{"name": "series one", "unit": "", "x_label": "week", "points": [[k * 4, rnd.random()] for k in range(frames)]},
                       {"name": "series two", "unit": "", "x_label": "week", "points": [[k * 4, rnd.random()] for k in range(frames)]}],
            "checks": [{"name": "check %s %s" % (bid, tag), "passed": bi % 2 == 0,
                        "a": {"label": "alpha %s" % bid, "value": 0.61}, "b": {"label": "beta %s" % bid, "value": 0.22},
                        "relation": ">", "detail": "detail text", "frame": "week 8" if bi == 1 else None}],
        })
    return {"world": {"bundle": "coast_range", "width": w, "height": h, "elevation": elev},
            "generated": "2026-12-08T00:00:00Z", "beats": beats}


def test_report_written_and_self_contained(tmp_path):
    png = str(tmp_path / "cap.png")
    tiny_png(png)
    run = make_run(12, 10, capture=png)
    path = sr.write_report(run, str(tmp_path / "out"))
    assert os.path.isfile(path) and path.endswith("index.html")
    text = open(path, encoding="utf-8").read()
    for b in run["beats"]:
        assert b["id"] in text and b["title"] in text
        for c in b["checks"]:
            assert c["name"] in text
            assert c["a"]["label"] in text and c["b"]["label"] in text
            assert "0.61" in text and "0.22" in text
    assert "http" not in text
    assert "<script" not in text
    for m in re.finditer(r'src="([^"]*)"', text):
        assert m.group(1).startswith("data:"), m.group(1)
    assert text.count("data:image/png;base64,") == 1  # only the one captured frame
    assert "PASS" in text and "FAIL" in text
    assert "<polyline" in text and "class=\"arrow\"" in text


def test_rewritten_on_each_run(tmp_path):
    out = str(tmp_path / "o")
    p = sr.write_report(make_run(8, 6, tag="first"), out)
    first = open(p, encoding="utf-8").read()
    p2 = sr.write_report(make_run(8, 6, tag="second", seed=7), out)
    second = open(p2, encoding="utf-8").read()
    assert p == p2 and first != second
    assert "check seasons second" in second and "check seasons first" not in second


def test_no_capture_no_img(tmp_path):
    text = open(sr.write_report(make_run(6, 6), str(tmp_path)), encoding="utf-8").read()
    assert "<img" not in text


def test_hex_layout_oddq():
    g = sr._Geom(3, 2, [1.0] * 6)
    assert g.centres[0] == (0.0, 0.0)
    assert math.isclose(g.centres[1][1], math.sqrt(3) * 0.5)  # odd column shifted half a cell down
    assert math.isclose(g.centres[1][0], 1.5)
    assert math.isclose(g.centres[3][1], math.sqrt(3))  # next row


def test_size_budget_and_sample():
    run = make_run(60, 50, frames=13)  # 3000 cells
    path = sr.write_report(run, os.path.join(sr.DEFAULT_OUT_DIR, "sample"))
    size = os.path.getsize(path)
    print("sample size bytes", size)
    assert size < 15 * 1024 * 1024


def test_summary_written_with_every_check_and_no_cell_arrays(tmp_path):
    import json
    run = make_run(8, 6)
    run["watch"] = {"enabled": True, "layers_shown": ["weather.temperature"]}
    path = sr.write_summary(run, str(tmp_path))
    assert os.path.basename(path) == "summary.json"
    doc = json.load(open(path, encoding="utf-8"))
    assert doc["schema"] == sr.SUMMARY_SCHEMA and doc["watch"]["enabled"] is True
    names = [c["name"] for b in doc["beats"] for c in b["checks"]]
    assert names == [c["name"] for b in run["beats"] for c in b["checks"]]
    assert doc["totals"] == {"checks": 4, "passed": 2, "failed": 2} and doc["passed"] is False
    chk = doc["beats"][0]["checks"][0]
    assert chk["a"]["value"] == 0.61 and chk["b"]["value"] == 0.22 and abs(chk["margin"] - 0.39) < 1e-9
    assert chk["relation"] == ">" and chk["passed"] is True
    assert doc["beats"][1]["passed"] is False and len(doc["beats"][0]["series"]) == 2
    assert os.path.getsize(path) < 64 * 1024       # per-beat numbers only, no per-cell data


def test_summary_defaults_when_not_watching(tmp_path):
    import json
    doc = json.load(open(sr.write_summary(make_run(6, 6), str(tmp_path)), encoding="utf-8"))
    assert doc["watch"] == {"enabled": False, "layers_shown": []}


def _write_png(path, width, height, pixel, rgba=False):
    """Writes an 8-bit RGB(A) non-interlaced PNG (filter 0) whose pixel (x, y) is pixel(x, y)."""
    bpp = 4 if rgba else 3
    raw = bytearray()
    for y in range(height):
        raw.append(0)
        for x in range(width):
            r, g, b = pixel(x, y)
            raw += bytes((r, g, b, 255)[:bpp])

    def chunk(kind, body):
        c = struct.pack(">I", len(body)) + kind + body
        return c + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)
    data = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6 if rgba else 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(bytes(raw), 0)) + chunk(b"IEND", b""))
    with open(path, "wb") as f:
        f.write(data)


def _busy(x, y):
    return ((x * 7) % 256, (y * 5) % 256, ((x + y) * 3) % 256)


def test_check_capture_png_accepts_a_busy_frame(tmp_path):
    for rgba in (False, True):
        p = str(tmp_path / ("busy%d.png" % rgba))
        _write_png(p, 96, 80, _busy, rgba)
        fraction, colours = sr.check_capture_png(p)
        assert fraction > 0.5 and colours > 100


def test_check_capture_png_rejects_flat_tiny_missing_and_non_png(tmp_path):
    import pytest
    flat = str(tmp_path / "flat.png")
    _write_png(flat, 96, 80, lambda x, y: (10, 20, 30))
    with pytest.raises(AssertionError, match="blank"):
        sr.check_capture_png(flat)
    tiny = str(tmp_path / "tiny.png")
    _write_png(tiny, 4, 4, _busy)
    with pytest.raises(AssertionError, match="small"):
        sr.check_capture_png(tiny)
    with pytest.raises(AssertionError, match="missing"):
        sr.check_capture_png(str(tmp_path / "nope.png"))
    junk = str(tmp_path / "junk.png")
    open(junk, "wb").write(b"x" * 20000)
    with pytest.raises(AssertionError, match="not a PNG"):
        sr.check_capture_png(junk)


def test_capture_path_reaches_the_report_and_the_summary(tmp_path):
    import json
    png = str(tmp_path / "frame.png")
    _write_png(png, 96, 80, _busy)
    run = make_run(8, 6, capture=png)
    html_text = open(sr.write_report(run, str(tmp_path)), encoding="utf-8").read()
    assert html_text.count("data:image/png;base64,") == 1
    doc = json.load(open(sr.write_summary(run, str(tmp_path)), encoding="utf-8"))
    assert doc["beats"][0]["frames"][0]["capture"] == png


def test_living_beat_gets_a_chart_per_unit_group_and_keeps_every_week_in_the_summary(tmp_path):
    import json
    run = make_run(8, 6)
    weeks = range(1, 53)

    def series(name, unit):
        return {"name": name, "unit": unit, "x_label": "week", "points": [[k, 0.1 * (k % 7)] for k in weeks]}
    run["beats"].append({
        "id": "living", "title": "Living weather", "summary": "52 weekly steps", "fields": ["temperature", "precipitation"], "frames": [],
        "series": [series("mean land temperature", "temperature"), series("mean land wind speed", "wind speed"),
                   series("land wind speed spread", "wind speed"), series("storm lows", "storms"), series("raining share", "share")],
        "checks": [{"name": "wind spans 0.3", "passed": False, "a": {"label": "range", "value": 0.004}, "b": {"label": "floor", "value": 0.3},
                    "relation": ">", "detail": "AC 9", "frame": None}]})
    page = sr.build_html(run)
    section = page[page.index('id="beat-living"'):]
    assert section.count('<svg class="chart"') == 4                       # temperature, wind speed (two series share one), storms, share
    assert "wind speed spread" in section and "Checks (0/1 passed)" in section
    doc = json.load(open(sr.write_summary(run, str(tmp_path)), encoding="utf-8"))
    living = [b for b in doc["beats"] if b["id"] == "living"][0]
    assert [len(s["points"]) for s in living["series"]] == [52] * 5 and living["passed"] is False
    assert abs(living["checks"][0]["margin"] - (0.004 - 0.3)) < 1e-12
