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
