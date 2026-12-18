"""Weather showcase report generator (self-contained HTML, stdlib only).

Usage: ``write_report(run, out_dir) -> path`` writes ``<out_dir>/index.html`` (overwriting) and returns its path.
``DEFAULT_OUT_DIR`` is the absolute path of ``Cluiche/out/CoW/weather_showcase``.

DATA CONTRACT (``run`` is a plain dict)::

    {
      "world": {"bundle": "coast_range", "width": W, "height": H,
                "elevation": [float]*N},            # N = W*H, row-major (index = row*W + col), sea = elevation <= 0
      "generated": "ISO timestamp string",
      "beats": [
        {"id": "seasons", "title": "Seasons", "summary": "one sentence",
         "fields": ["temperature", "snow_pack"],      # map fields shown per frame, in order
         "frames": [ {"label": "week 4", "week": 4, "step_day": 28,
                      "fields": {"temperature": [float]*N, "snow_pack": [float]*N},
                      "wind": {"direction": [float]*N, "speed": [float]*N} or None,
                      "capture": "abs/path.png" or None} ],
         "series": [ {"name": "mean land temperature", "unit": "", "points": [[x, y], ...], "x_label": "week"} ],
         "checks": [ {"name": "...", "passed": True,
                      "a": {"label": "...", "value": 0.61}, "b": {"label": "...", "value": 0.22},
                      "relation": ">", "detail": "optional text", "frame": "week 28" or None} ] }
      ],
      "field_ranges": {"temperature": [0, 1], "pressure_anomaly": [-1, 1]}   # optional; default = [min, max] of data
    }

Conventions
  * Wind direction is radians in [0, 2pi), counter-clockwise on screen from east (same as
    Dia::Geometry2D::HexTopology::DirectionVector: arrow = (cos t, -sin t), y-down); speed in [0, 1].
  * A check with ``frame`` equal to a frame ``label`` is drawn beside that frame's picture; others at beat level.
  * ``capture`` (optional PNG path) is embedded as a base64 data: URI next to the same frame's map; absent = nothing.
  * Signed fields (names ending in ``_anomaly``, or any field whose range spans zero) use a diverging scale
    centred on 0; the rest use a sequential single-hue scale.
  * Missing optional values (``wind`` None, no ``series``) just omit that part.

HEX LAYOUT: rectangular flat-top odd-q. Odd COLUMNS are shifted half a cell down, row grows downward (y-down),
index = row*W + col; centre = (1.5*s*col, sqrt(3)*s*(row + 0.5*(col&1))). Source:
Dia/DiaGeometry2D/Grid/HexTopology.h (CellCenter) and Dia/DiaGraphics/CellField/CellGridDesc.h
(topology "hex.flat.oddq").

The output has no scripts, no external fonts/URLs, and no src= other than data: URIs.
"""
import base64
import html
import math
import os
import struct
import zlib

DEFAULT_OUT_DIR = os.path.abspath(os.path.join(
    os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "..", "..", "out", "CoW", "weather_showcase"))

_SQ3 = math.sqrt(3.0)
_LEVELS = 32
_CELL = 1.0  # hex size (centre-to-corner) in map user units

# --- colour ramps (light-surface lightest->darkest; dark mode reverses lightness so "more" = brighter) ---
_RAMPS = {
    "blue":   ((236, 243, 252), (16, 62, 140)),
    "amber":  ((253, 244, 226), (150, 70, 6)),
    "teal":   ((232, 246, 244), (10, 100, 92)),
    "violet": ((244, 238, 251), (88, 44, 150)),
}
_DIV = {"neg": (31, 94, 190), "pos": (196, 82, 12), "mid_light": (245, 245, 245), "mid_dark": (60, 62, 66)}
_FIELD_RAMP = {"temperature": "amber", "pressure": "violet", "snow_pack": "teal"}
_SERIES_LIGHT = ["#2f6fdb", "#c75a0a", "#12806f", "#7b4cc2"]
_SERIES_DARK = ["#6aa0ff", "#ff9a4d", "#4cc9b0", "#b894f0"]


def _lerp(a, b, t):
    return tuple(a[i] + (b[i] - a[i]) * t for i in range(3))


def _hex(c):
    return "#%02x%02x%02x" % tuple(max(0, min(255, int(round(v)))) for v in c)


def _ramp_colour(name, t, dark):
    lo, hi = _RAMPS[name]
    if dark:  # low values sit near the dark surface, high values glow
        return _hex(_lerp((34, 38, 46), _lerp(hi, (255, 255, 255), 0.45), t))
    return _hex(_lerp(lo, hi, t))


def _div_colour(t, dark):  # t in [0,1], 0.5 = neutral
    mid = _DIV["mid_dark"] if dark else _DIV["mid_light"]
    if t < 0.5:
        end = _DIV["neg"]
        end = _lerp(end, (255, 255, 255), 0.35) if dark else end
        return _hex(_lerp(mid, end, (0.5 - t) * 2))
    end = _DIV["pos"]
    end = _lerp(end, (255, 255, 255), 0.35) if dark else end
    return _hex(_lerp(mid, end, (t - 0.5) * 2))


def _css():
    rules = []
    for dark in (False, True):
        r = []
        for name in _RAMPS:
            for i in range(_LEVELS):
                r.append(".%s%d{fill:%s}" % (name[0] + name[1], i, _ramp_colour(name, i / (_LEVELS - 1), dark)))
        for i in range(_LEVELS):
            r.append(".dv%d{fill:%s}" % (i, _div_colour(i / (_LEVELS - 1), dark)))
        rules.append("".join(r))
    light, dark = rules
    return """
:root{color-scheme:light dark;--bg:#fafaf9;--fg:#1c1c1e;--mute:#5c5c63;--card:#fff;--line:#d9d9de;--grid:#ececf0;
--sea:#7a8794;--coast:#2a2f36;--ok:#146c2e;--okbg:#e3f4e8;--bad:#a4151b;--badbg:#fbe5e6;--s0:%s;--s1:%s;--s2:%s;--s3:%s}
@media (prefers-color-scheme:dark){:root{--bg:#121316;--fg:#e8e8ec;--mute:#a0a0a8;--card:#1b1d21;--line:#363940;--grid:#2a2d33;
--sea:#0b0d10;--coast:#c9ced6;--ok:#7bd88f;--okbg:#17301e;--bad:#ff8c90;--badbg:#3a1a1c;--s0:%s;--s1:%s;--s2:%s;--s3:%s}}
body{margin:0;padding:24px;background:var(--bg);color:var(--fg);font:14px/1.45 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif}
h1{margin:0 0 4px;font-size:22px}h2{margin:0 0 2px;font-size:18px}h3{margin:16px 0 6px;font-size:14px;color:var(--mute);font-weight:600}
.meta,.sum{color:var(--mute)}.beat{background:var(--card);border:1px solid var(--line);border-radius:8px;padding:16px;margin:20px 0}
.frames{display:flex;flex-wrap:wrap;gap:14px}.frame{border:1px solid var(--line);border-radius:6px;padding:8px;background:var(--card);max-width:100%%}
.frame h4{margin:0 0 6px;font-size:13px}.maps{display:flex;flex-wrap:wrap;gap:10px;align-items:flex-start}
figure{margin:0}figcaption{font-size:12px;color:var(--mute);margin-top:2px}svg.map{display:block;max-width:100%%;height:auto}
.cap img{display:block;max-width:360px;height:auto;border:1px solid var(--line)}
.sea{fill:var(--sea);fill-opacity:.38}.coast{fill:none;stroke:var(--coast);stroke-width:.12;stroke-linecap:round}
.arrow{stroke:var(--fg);stroke-width:.14;fill:none;stroke-linecap:round}.arrowhead{fill:var(--fg)}
.checks{width:100%%;border-collapse:collapse;margin-top:6px}.checks td,.checks th{padding:4px 8px;border-top:1px solid var(--line);text-align:left;vertical-align:top}
.badge{display:inline-block;padding:1px 8px;border-radius:10px;font-weight:700;font-size:12px;white-space:nowrap}
.pass{color:var(--ok);background:var(--okbg)}.fail{color:var(--bad);background:var(--badbg)}
.chk{margin-top:6px;font-size:12px}.chk .vals{color:var(--mute)}
.charts{display:flex;flex-wrap:wrap;gap:16px}.chart text{fill:var(--mute);font-size:11px}.chart .ax{stroke:var(--mute);stroke-width:1}
.chart .gr{stroke:var(--grid);stroke-width:1}.chart .ln{fill:none;stroke-width:2;stroke-linejoin:round}
.chart .tl{font-size:12px;fill:var(--fg)}.legend{display:flex;gap:14px;flex-wrap:wrap;font-size:12px;margin-top:2px}
.sw{display:inline-block;width:14px;height:3px;margin-right:5px;vertical-align:middle}
.lg text{fill:var(--mute);font-size:10px}
%s
@media (prefers-color-scheme:dark){%s}
""" % (tuple(_SERIES_LIGHT) + tuple(_SERIES_DARK) + (light, dark))


# ---------------------------------------------------------------- geometry

class _Geom:
    def __init__(self, w, h, elevation):
        self.w, self.h = w, h
        self.elev = elevation
        self.centres = [(1.5 * _CELL * (i % w), _SQ3 * _CELL * (i // w + 0.5 * ((i % w) & 1))) for i in range(w * h)]
        self.pad = _CELL * 1.2
        self.vw = 1.5 * _CELL * (w - 1) + 2 * _CELL + 2 * self.pad * 0.5
        self.vh = _SQ3 * _CELL * (h + 0.5) + self.pad
        self.ox = _CELL + self.pad * 0.5
        self.oy = _SQ3 * _CELL * 0.5 + self.pad * 0.5
        self.corners = [(_CELL * math.cos(math.radians(60 * k)), _CELL * math.sin(math.radians(60 * k))) for k in range(6)]
        self.is_sea = [e <= 0 for e in elevation]
        self._index = {(round(x, 3), round(y, 3)): i for i, (x, y) in enumerate(self.centres)}

    def pos(self, i):
        x, y = self.centres[i]
        return x + self.ox, y + self.oy

    def neighbour(self, i, k):
        # edge k joins corners k and k+1; its outward normal is at 30+60k degrees (y-down screen angles)
        a = math.radians(30 + 60 * k)
        x, y = self.centres[i]
        return self._index.get((round(x + _SQ3 * _CELL * math.cos(a), 3), round(y + _SQ3 * _CELL * math.sin(a), 3)))

    def hex_path_rel(self):
        pts = self.corners
        s = "M%s %s" % (_f(pts[0][0]), _f(pts[0][1]))
        for k in range(1, 6):
            s += "l%s %s" % (_f(pts[k][0] - pts[k - 1][0]), _f(pts[k][1] - pts[k - 1][1]))
        return s + "z"

    def sea_path(self):
        return "".join("M%s %s%s" % (_f(self.pos(i)[0] + self.corners[0][0]), _f(self.pos(i)[1] + self.corners[0][1]),
                                      self._rel_hex_tail()) for i in range(len(self.centres)) if self.is_sea[i])

    def _rel_hex_tail(self):
        pts = self.corners
        return "".join("l%s %s" % (_f(pts[k][0] - pts[k - 1][0]), _f(pts[k][1] - pts[k - 1][1])) for k in range(1, 6)) + "z"

    def coast_path(self):
        out = []
        for i in range(len(self.centres)):
            if self.is_sea[i]:
                continue
            cx, cy = self.pos(i)
            for k in range(6):
                j = self.neighbour(i, k)
                if j is not None and self.is_sea[j]:
                    a, b = self.corners[k], self.corners[(k + 1) % 6]
                    out.append("M%s %sL%s %s" % (_f(cx + a[0]), _f(cy + a[1]), _f(cx + b[0]), _f(cy + b[1])))
        return "".join(out)


def _f(v):
    s = "%.2f" % v
    if "." in s:
        s = s.rstrip("0").rstrip(".")
    return "0" if s in ("-0", "") else s


# ---------------------------------------------------------------- field scales

def _is_signed(name, rng):
    return name.endswith("_anomaly") or (rng[0] < 0 < rng[1])


def _field_range(run, name):
    given = (run.get("field_ranges") or {}).get(name)
    if given:
        return float(given[0]), float(given[1])
    lo, hi = None, None
    for b in run["beats"]:
        for fr in b.get("frames", []):
            vals = fr.get("fields", {}).get(name)
            if vals:
                m, M = min(vals), max(vals)
                lo = m if lo is None else min(lo, m)
                hi = M if hi is None else max(hi, M)
    if lo is None:
        return 0.0, 1.0
    if hi - lo < 1e-9:
        hi = lo + 1.0
    return lo, hi


def _scale(name, rng):
    """Return (css class prefix, signed, lo, hi)."""
    lo, hi = rng
    if _is_signed(name, rng):
        m = max(abs(lo), abs(hi)) or 1.0
        return "dv", True, -m, m
    ramp = _FIELD_RAMP.get(name, "blue")
    return ramp[0] + ramp[1], False, lo, hi


def _level(v, lo, hi):
    t = (v - lo) / (hi - lo) if hi > lo else 0.0
    return max(0, min(_LEVELS - 1, int(t * _LEVELS)))


# ---------------------------------------------------------------- svg pieces

def _esc(s):
    return html.escape(str(s), quote=True)


def _fmt(v):
    if isinstance(v, bool):
        return str(v)
    if isinstance(v, (int, float)):
        return ("%.4g" % v)
    return _esc(v)


def _map_svg(geom, name, values, rng, wind):
    prefix, _signed, lo, hi = _scale(name, rng)
    groups = {}
    for i, v in enumerate(values):
        groups.setdefault(_level(v, lo, hi), []).append(i)
    parts = []
    for lvl in sorted(groups):
        uses = "".join('<use href="#h" x="%s" y="%s"/>' % (_f(geom.pos(i)[0]), _f(geom.pos(i)[1])) for i in groups[lvl])
        parts.append('<g class="%s%d">%s</g>' % (prefix, lvl, uses))
    parts.append('<use href="#sea" class="sea"/><use href="#coast" class="coast"/>')
    if wind:
        d, sp = wind["direction"], wind["speed"]
        arrows = []
        for r in range(0, geom.h, 3):
            for c in range(0, geom.w, 3):
                i = r * geom.w + c
                s = sp[i]
                if s <= 0.02:
                    continue
                L = 0.5 + 2.0 * s  # arrow length in hex units
                dx, dy = math.cos(d[i]), -math.sin(d[i])
                cx, cy = geom.pos(i)
                x0, y0, x1, y1 = cx - dx * L / 2, cy - dy * L / 2, cx + dx * L / 2, cy + dy * L / 2
                hx, hy = -dy, dx  # head wings
                ah = 0.45
                arrows.append("M%s %sL%s %sM%s %sL%s %sL%s %s" % (
                    _f(x0), _f(y0), _f(x1), _f(y1),
                    _f(x1 - dx * ah + hx * ah * .6), _f(y1 - dy * ah + hy * ah * .6), _f(x1), _f(y1),
                    _f(x1 - dx * ah - hx * ah * .6), _f(y1 - dy * ah - hy * ah * .6)))
        if arrows:
            parts.append('<path class="arrow" d="%s"/>' % "".join(arrows))
    return '<svg class="map" viewBox="0 0 %s %s" width="%d" role="img" aria-label="%s map">%s</svg>' % (
        _f(geom.vw), _f(geom.vh), min(360, int(geom.vw * 6)), _esc(name), "".join(parts))


def _legend_svg(name, rng):
    prefix, signed, lo, hi = _scale(name, rng)
    w, h = 110, 8
    cells = "".join('<rect class="%s%d" x="%s" y="0" width="%s" height="%d"/>' % (
        prefix, i, _f(i * w / _LEVELS), _f(w / _LEVELS + 0.3), h) for i in range(_LEVELS))
    mid = '<text x="%d" y="%d" text-anchor="middle">0</text>' % (w // 2, h + 11) if signed else ""
    return ('<svg class="lg" width="%d" height="%d" role="img" aria-label="%s legend %s to %s">%s'
            '<text x="0" y="%d">%s</text><text x="%d" y="%d" text-anchor="end">%s</text>%s</svg>' % (
                w, h + 14, _esc(name), _fmt(lo), _fmt(hi), cells, h + 11, _fmt(lo), w, h + 11, _fmt(hi), mid))


def _nice_ticks(lo, hi, n=5):
    if hi <= lo:
        return [lo]
    raw = (hi - lo) / n
    mag = 10 ** math.floor(math.log10(raw))
    step = min((m * mag for m in (1, 2, 2.5, 5, 10) if m * mag >= raw), default=raw)
    t = math.ceil(lo / step - 1e-9) * step
    out = []
    while t <= hi + 1e-9:
        out.append(round(t, 10))
        t += step
    return out


def _chart_svg(series_list):
    W, H, L, R, T, B = 440, 220, 46, 90, 14, 40
    xs = [p[0] for s in series_list for p in s["points"]]
    ys = [p[1] for s in series_list for p in s["points"]]
    if not xs:
        return ""
    x0, x1 = min(xs), max(xs)
    y0, y1 = min(ys), max(ys)
    if x1 == x0:
        x1 = x0 + 1
    pad = (y1 - y0) * 0.08 or 0.5
    y0, y1 = y0 - pad, y1 + pad
    px = lambda x: L + (x - x0) / (x1 - x0) * (W - L - R)
    py = lambda y: H - B - (y - y0) / (y1 - y0) * (H - T - B)
    out = ['<svg class="chart" width="%d" height="%d" viewBox="0 0 %d %d" role="img" aria-label="time series">' % (W, H, W, H)]
    for t in _nice_ticks(y0, y1):
        out.append('<line class="gr" x1="%d" x2="%d" y1="%s" y2="%s"/><text x="%d" y="%s" text-anchor="end">%s</text>' % (
            L, W - R, _f(py(t)), _f(py(t)), L - 5, _f(py(t) + 4), _fmt(t)))
    for t in _nice_ticks(x0, x1, 6):
        out.append('<line class="ax" x1="%s" x2="%s" y1="%d" y2="%d"/><text x="%s" y="%d" text-anchor="middle">%s</text>' % (
            _f(px(t)), _f(px(t)), H - B, H - B + 4, _f(px(t)), H - B + 16, _fmt(t)))
    out.append('<line class="ax" x1="%d" x2="%d" y1="%d" y2="%d"/><line class="ax" x1="%d" x2="%d" y1="%d" y2="%d"/>' % (
        L, W - R, H - B, H - B, L, L, T, H - B))
    out.append('<text x="%s" y="%d" text-anchor="middle">%s</text>' % (
        _f((L + W - R) / 2), H - 6, _esc(series_list[0].get("x_label", ""))))
    for n, s in enumerate(series_list):
        pts = s["points"]
        if not pts:
            continue
        col = "var(--s%d)" % (n % 4)
        out.append('<polyline class="ln" style="stroke:%s" points="%s"/>' % (
            col, " ".join("%s,%s" % (_f(px(p[0])), _f(py(p[1]))) for p in pts)))
        for p in pts:
            out.append('<circle cx="%s" cy="%s" r="3" style="fill:%s"><title>%s: %s=%s, %s=%s</title></circle>' % (
                _f(px(p[0])), _f(py(p[1])), col, _esc(s["name"]), _esc(s.get("x_label", "x")), _fmt(p[0]),
                _esc(s["name"]), _fmt(p[1])))
        lx, ly = pts[-1]
        out.append('<text class="tl" x="%s" y="%s">%s</text>' % (_f(px(lx) + 6), _f(py(ly) + 4 + n * 0), _esc(s["name"][:14])))
    out.append("</svg>")
    return "".join(out)


def _check_html(c):
    ok = c.get("passed")
    badge = '<span class="badge %s">%s</span>' % ("pass" if ok else "fail", "&#10003; PASS" if ok else "&#10007; FAIL")
    a, b = c.get("a") or {}, c.get("b") or {}
    vals = '%s: <b>%s</b> &nbsp;%s&nbsp; %s: <b>%s</b>' % (
        _esc(a.get("label", "a")), _fmt(a.get("value")), _esc(c.get("relation", "")), _esc(b.get("label", "b")),
        _fmt(b.get("value")))
    det = '<div class="vals">%s</div>' % _esc(c["detail"]) if c.get("detail") else ""
    return '<div class="chk">%s <b>%s</b><div class="vals">%s</div>%s</div>' % (badge, _esc(c.get("name", "")), vals, det)


def check_capture_png(path, min_bytes=10000, min_fraction=0.10, min_colours=8):
    """Validates a game capture: a real non-interlaced 8-bit RGB/RGBA PNG, not tiny, not one flat colour.
    Returns (fraction of sampled pixels that differ from the dominant colour, distinct sampled colours); raises AssertionError."""
    assert os.path.isfile(path), "capture missing: %s" % path
    data = open(path, "rb").read()
    assert len(data) >= min_bytes, "suspiciously small PNG (%d bytes): %s" % (len(data), path)
    assert data[:8] == b"\x89PNG\r\n\x1a\n", "not a PNG: %s" % path
    pos, idat, width, height, bpp = 8, b"", 0, 0, 0
    while pos < len(data):
        n, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        if kind == b"IHDR":
            width, height, depth, ctype, _c, _f, interlace = struct.unpack(">IIBBBBB", body)
            assert depth == 8 and ctype in (2, 6) and interlace == 0, "unsupported PNG layout %r: %s" % ((depth, ctype, interlace), path)
            bpp = 3 if ctype == 2 else 4
        elif kind == b"IDAT":
            idat += body
        pos += 12 + n
    assert width > 0 and height > 0 and idat, "PNG has no image data: %s" % path
    raw = zlib.decompress(idat)
    stride = width * bpp
    counts, prev = {}, bytearray(stride)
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
                pp = a + b - cc
                pa, pb, pc = abs(pp - a), abs(pp - b), abs(pp - cc)
                line[i] = (line[i] + (a if (pa <= pb and pa <= pc) else (b if pb <= pc else cc))) & 255
        if y % 2 == 0:
            for x in range(0, width, 2):
                px = bytes(line[x * bpp:x * bpp + 3])
                counts[px] = counts.get(px, 0) + 1
        prev = line
    fraction = 1.0 - max(counts.values()) / sum(counts.values())
    assert fraction > min_fraction and len(counts) > min_colours, \
        "capture looks blank (%.3f non-background, %d colours): %s" % (fraction, len(counts), path)
    return fraction, len(counts)


def _png_data_uri(path):
    try:
        with open(path, "rb") as f:
            return "data:image/png;base64," + base64.b64encode(f.read()).decode("ascii")
    except OSError:
        return None


def _beat_html(run, geom, beat):
    checks = beat.get("checks", [])
    labels = {fr.get("label") for fr in beat.get("frames", [])}
    out = ['<section class="beat" id="beat-%s"><h2>%s</h2><div class="sum">%s</div>' % (
        _esc(beat["id"]), _esc(beat["title"]), _esc(beat.get("summary", "")))]
    fields = beat.get("fields", [])
    ranges = {f: _field_range(run, f) for f in fields}
    if beat.get("frames"):
        out.append("<h3>Maps per frame</h3><div class=\"frames\">")
        for fr in beat["frames"]:
            out.append('<div class="frame"><h4>%s <span class="meta">(day %s)</span></h4><div class="maps">' % (
                _esc(fr.get("label", "")), _esc(fr.get("step_day", ""))))
            for f in fields:
                vals = fr.get("fields", {}).get(f)
                if vals is None:
                    continue
                wind = fr.get("wind") if f == fields[0] else None
                out.append("<figure>%s<figcaption>%s%s</figcaption>%s</figure>" % (
                    _map_svg(geom, f, vals, ranges[f], wind), _esc(f), " + wind" if wind else "",
                    _legend_svg(f, ranges[f])))
            if fr.get("capture"):
                uri = _png_data_uri(fr["capture"])
                if uri:
                    out.append('<figure class="cap"><img src="%s" alt="game capture, %s"><figcaption>game capture</figcaption></figure>' % (
                        uri, _esc(fr.get("label", ""))))
            out.append("</div>")
            for c in checks:
                if c.get("frame") and c["frame"] == fr.get("label"):
                    out.append(_check_html(c))
            out.append("</div>")
        out.append("</div>")
    series = beat.get("series", [])
    if series:
        out.append("<h3>Time series</h3><div class=\"charts\">")
        groups = {}
        for s in series:
            groups.setdefault(s.get("unit", ""), []).append(s)
        for unit, ss in groups.items():
            out.append("<div>%s<div class=\"legend\">%s</div></div>" % (
                _chart_svg(ss), "".join('<span><span class="sw" style="background:var(--s%d)"></span>%s%s</span>' % (
                    n % 4, _esc(s["name"]), (" (%s)" % _esc(unit)) if unit else "") for n, s in enumerate(ss))))
        out.append("</div>")
    beat_level = [c for c in checks if not c.get("frame") or c["frame"] not in labels]
    if checks:
        npass = sum(1 for c in checks if c.get("passed"))
        out.append("<h3>Checks (%d/%d passed)</h3>" % (npass, len(checks)))
        out.extend(_check_html(c) for c in beat_level)
    out.append("</section>")
    return "".join(out)


def build_html(run):
    world = run["world"]
    geom = _Geom(world["width"], world["height"], world["elevation"])
    beats = run.get("beats", [])
    total = sum(len(b.get("checks", [])) for b in beats)
    passed = sum(1 for b in beats for c in b.get("checks", []) if c.get("passed"))
    toc = "".join('<a href="#beat-%s">%s</a> ' % (_esc(b["id"]), _esc(b["title"])) for b in beats)
    defs = ('<svg width="0" height="0" style="position:absolute" aria-hidden="true"><defs>'
            '<path id="h" d="%s"/><path id="sea" d="%s"/><path id="coast" d="%s"/></defs></svg>' % (
                _hex_at_origin(geom), geom.sea_path(), geom.coast_path()))
    body = "".join(_beat_html(run, geom, b) for b in beats)
    return ('<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">'
            '<title>Weather showcase</title><style>%s</style></head><body>%s<h1>Weather showcase</h1>'
            '<div class="meta">bundle %s &middot; %sx%s cells &middot; generated %s &middot; %d/%d checks passed '
            '<span class="badge %s">%s</span></div><nav>%s</nav>%s</body></html>' % (
                _css(), defs, _esc(world.get("bundle", "")), world["width"], world["height"], _esc(run.get("generated", "")),
                passed, total, "pass" if passed == total else "fail", "&#10003; ALL PASS" if passed == total else "&#10007; FAILURES",
                toc, body))


def _hex_at_origin(geom):
    return geom.hex_path_rel_from_origin() if hasattr(geom, "hex_path_rel_from_origin") else (
        "M%s %s%s" % (_f(geom.corners[0][0]), _f(geom.corners[0][1]), geom._rel_hex_tail()))


def write_report(run, out_dir):
    os.makedirs(out_dir, exist_ok=True)
    path = os.path.join(out_dir, "index.html")
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(build_html(run))
    return path


SUMMARY_SCHEMA = 1


def build_summary(run):
    """The machine-readable run record: per-beat measured series and every check (both values, relation, margin, pass/fail).
    No per-cell arrays, so a run can be verified without the HTML and a later report-only tool can read it."""
    beats, total, failed = [], 0, 0
    for b in run.get("beats", []):
        checks = []
        for c in b.get("checks", []):
            a, bb = float(c["a"]["value"]), float(c["b"]["value"])
            total += 1
            failed += 0 if c["passed"] else 1
            checks.append({"name": c["name"], "passed": bool(c["passed"]),
                           "a": {"label": c["a"]["label"], "value": a}, "b": {"label": c["b"]["label"], "value": bb},
                           "relation": c["relation"], "margin": a - bb, "frame": c.get("frame"), "detail": c.get("detail", "")})
        beats.append({"id": b["id"], "title": b["title"], "passed": all(c["passed"] for c in checks),
                      "frames": [{"label": f["label"], "week": f["week"], "step_day": f["step_day"], "capture": f.get("capture")}
                                 for f in b.get("frames", [])],
                      "series": [{"name": s["name"], "x_label": s.get("x_label", ""), "points": s["points"]} for s in b.get("series", [])],
                      "checks": checks})
    world = run.get("world", {})
    return {"schema": SUMMARY_SCHEMA, "generated": run.get("generated", ""),
            "world": {"bundle": world.get("bundle"), "width": world.get("width"), "height": world.get("height")},
            "watch": run.get("watch", {"enabled": False, "layers_shown": []}),
            "passed": failed == 0, "totals": {"checks": total, "passed": total - failed, "failed": failed},
            "beats": beats}


def write_summary(run, out_dir):
    import json
    os.makedirs(out_dir, exist_ok=True)
    path = os.path.join(out_dir, "summary.json")
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(build_summary(run), f, indent=1)
    return path
