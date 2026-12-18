"""Unit tests for editor_ui.EditorUi against a stub DevTools server (no editor, no DiaCLI).

The stub speaks just enough CDP: GET /json, Target.getTargets/attachToTarget, Runtime.evaluate (answered from a table of
fake elements, keyed by the `/*op:NAME*/` and `/*args:JSON*/` markers the helper puts in each expression), Input.* and
Page.captureScreenshot. Every command it receives is recorded in `stub.log`.
"""
import base64
import json
import re
import threading
import time
from http.server import BaseHTTPRequestHandler, HTTPServer

import pytest
from websockets.sync.server import serve

from editor_ui import EditorUi, EditorUiTimeout

PLUGIN = "PluginA"
PNG = b"\x89PNG\r\n\x1a\nfakepng"


class StubDevTools:
    def __init__(self):
        self.log = []                 # (method, params, sessionId)
        self.elements = {}            # testid -> dict(x, y, w, h, visible, text, attrs)
        self.iframe = {"x": 100, "y": 50, "w": 800, "h": 600}
        self.dom = "<html><body><div data-testid='present'></div></body></html>"
        self.send_events = False
        self._ws_server = serve(self._handle, "127.0.0.1", 0)
        self.ws_port = self._ws_server.socket.getsockname()[1]
        threading.Thread(target=self._ws_server.serve_forever, daemon=True).start()
        stub = self

        class H(BaseHTTPRequestHandler):
            def do_GET(self):
                body = json.dumps([
                    {"type": "page", "url": "dia://editor/index.html",
                     "webSocketDebuggerUrl": f"ws://127.0.0.1:{stub.ws_port}/devtools/page/1"}]).encode()
                self.send_response(200)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

            def log_message(self, *a):
                pass

        self._http = HTTPServer(("127.0.0.1", 0), H)
        self.port = self._http.server_address[1]
        threading.Thread(target=self._http.serve_forever, daemon=True).start()

    def close(self):
        self._http.shutdown()
        self._http.server_close()
        self._ws_server.shutdown()

    def methods(self):
        return [m for m, _, _ in self.log]

    def _handle(self, ws):
        for raw in ws:
            msg = json.loads(raw)
            method, params, sid = msg["method"], msg.get("params", {}), msg.get("sessionId")
            self.log.append((method, params, sid))
            if self.send_events:
                ws.send(json.dumps({"method": "Page.frameNavigated", "params": {}}))
                ws.send(json.dumps({"id": 9999, "result": {}, "sessionId": "other"}))
            ws.send(json.dumps({"id": msg["id"], "result": self._result(method, params, sid)}))

    def _result(self, method, params, sid):
        if method == "Target.getTargets":
            return {"targetInfos": [
                {"targetId": "T0", "type": "page", "url": "dia://editor/index.html"},
                {"targetId": "T1", "type": "iframe", "url": f"dia://plugins/{PLUGIN}/index.html"}]}
        if method == "Target.attachToTarget":
            return {"sessionId": "S1"}
        if method == "Page.captureScreenshot":
            return {"data": base64.b64encode(PNG).decode()}
        if method == "Runtime.evaluate":
            return {"result": {"type": "object", "value": self._eval(params["expression"], sid)}}
        return {}

    def _eval(self, expr, sid):
        op = re.search(r"/\*op:(\w+)\*/", expr).group(1)
        args = json.loads(re.search(r"/\*args:(.*?)\*/", expr, re.S).group(1))
        if op == "iframeRect":
            assert sid is None, "iframe rect must be read on the page session"
            return self.iframe
        assert sid == "S1", "element reads must use the plug-in child session"
        if op == "dom":
            return self.dom
        if op == "count":
            return sum(1 for t in self.elements if t.startswith(args["prefix"]))
        el = self.elements.get(args.get("testid"))
        if op == "probe":
            return None if el is None else {k: el[k] for k in ("x", "y", "w", "h", "visible")}
        if op == "text":
            return None if el is None else el["text"]
        if op == "attr":
            return None if el is None else el["attrs"].get(args["name"])
        return True  # scroll, focusSelect


def el(x=10, y=20, w=40, h=10, visible=True, text="", **attrs):
    return {"x": x, "y": y, "w": w, "h": h, "visible": visible, "text": text, "attrs": attrs}


@pytest.fixture
def stub():
    s = StubDevTools()
    yield s
    s.close()


@pytest.fixture
def ui(stub):
    u = EditorUi(stub.port)
    yield u
    u.close()


def input_events(stub):
    return [(m, p) for m, p, _ in stub.log if m.startswith("Input.")]


def test_click_sends_move_press_release_at_centre_with_iframe_offset(stub, ui):
    stub.elements["btn"] = el(x=10, y=20, w=40, h=10)
    ui.plugin(PLUGIN).click("btn")
    ev = input_events(stub)
    assert [p["type"] for _, p in ev] == ["mouseMoved", "mousePressed", "mouseReleased"]
    for _, p in ev:
        assert (p["x"], p["y"]) == (10 + 20 + 100, 20 + 5 + 50)
    assert ev[1][1]["button"] == "left" and ev[1][1]["clickCount"] == 1 and ev[1][1]["buttons"] == 1
    assert ev[2][1]["buttons"] == 0
    assert all(sid is None for m, _, sid in stub.log if m.startswith("Input."))


def test_click_recomputes_iframe_offset_every_time(stub, ui):
    stub.elements["btn"] = el(x=0, y=0, w=2, h=2)
    p = ui.plugin(PLUGIN)
    p.click("btn")
    stub.iframe = {"x": 300, "y": 70, "w": 1, "h": 1}
    p.click("btn")
    pressed = [pr for _, pr in input_events(stub) if pr["type"] == "mousePressed"]
    assert [(q["x"], q["y"]) for q in pressed] == [(101, 51), (301, 71)]


def test_click_waits_between_events(stub, ui):
    stub.elements["btn"] = el()
    t0 = time.monotonic()
    ui.plugin(PLUGIN).click("btn")
    assert time.monotonic() - t0 >= 0.14


def test_missing_testid_times_out_with_diagnostics(stub, ui):
    t0 = time.monotonic()
    with pytest.raises(EditorUiTimeout) as e:
        ui.plugin(PLUGIN).wait_for("no-such-id", timeout=0.5)
    assert time.monotonic() - t0 < 2.0
    msg = str(e.value)
    assert "no-such-id" in msg and PLUGIN in msg and "<html>" in msg and "data-testid='present'" in msg


def test_hidden_element_does_not_satisfy_wait_for(stub, ui):
    stub.elements["h"] = el(visible=False)
    with pytest.raises(EditorUiTimeout):
        ui.plugin(PLUGIN).wait_for("h", timeout=0.3)


def test_dom_dump_is_truncated(stub, ui):
    stub.dom = "<html>" + "x" * 100000
    with pytest.raises(EditorUiTimeout) as e:
        ui.plugin(PLUGIN).wait_for("nope", timeout=0.2)
    assert len(str(e.value)) < 30000


def test_fill_focuses_and_selects_then_inserts_text(stub, ui):
    stub.elements["inp"] = el()
    ui.plugin(PLUGIN).fill("inp", "hello")
    methods = stub.methods()
    ops = [p["expression"] for m, p, _ in stub.log if m == "Runtime.evaluate"]
    focus_idx = max(i for i, e in enumerate(ops) if "/*op:focusSelect*/" in e)
    insert = [(i, p) for i, (m, p, _) in enumerate(stub.log) if m == "Input.insertText"]
    assert len(insert) == 1 and insert[0][1]["text"] == "hello"
    eval_positions = [i for i, (m, _, _) in enumerate(stub.log) if m == "Runtime.evaluate"]
    assert eval_positions[focus_idx] < insert[0][0]
    assert "Input.dispatchMouseEvent" not in methods


def test_text_attr_count(stub, ui):
    stub.elements["row-1"] = el(text="Alpha", **{"aria-label": "first"})
    stub.elements["row-2"] = el(text="Beta")
    stub.elements["other"] = el()
    p = ui.plugin(PLUGIN)
    assert p.text("row-1") == "Alpha"
    assert p.attr("row-1", "aria-label") == "first"
    assert p.attr("row-2", "aria-label") is None
    assert p.count("row-") == 2
    assert p.count("zzz") == 0


def test_wait_until_polls_and_succeeds(stub, ui):
    calls = []

    def fn():
        calls.append(1)
        return len(calls) >= 3

    ui.plugin(PLUGIN).wait_until(fn, timeout=2)
    assert len(calls) == 3


def test_wait_until_times_out(stub, ui):
    t0 = time.monotonic()
    with pytest.raises(EditorUiTimeout) as e:
        ui.plugin(PLUGIN).wait_until(lambda: False, timeout=0.3)
    assert 0.25 <= time.monotonic() - t0 < 2.0
    assert PLUGIN in str(e.value)


def test_screenshot_writes_decoded_png(stub, ui, tmp_path):
    out = tmp_path / "shot.png"
    ui.screenshot(str(out))
    assert out.read_bytes() == PNG
    m, p, sid = [c for c in stub.log if c[0] == "Page.captureScreenshot"][0]
    assert sid is None


def test_reply_matching_skips_events_and_foreign_replies(stub, ui):
    stub.send_events = True
    stub.elements["a"] = el(text="ok")
    assert ui.plugin(PLUGIN).text("a") == "ok"


def test_selector_escapes_quotes(stub, ui):
    stub.elements['we"ird'] = el(text="t")
    assert ui.plugin(PLUGIN).text('we"ird') == "t"


def test_panel_presence_follows_iframe_element_on_page(stub, ui):
    h = ui.plugin(PLUGIN)
    assert h.panel_present()
    h.wait_panel(timeout=1)
    stub.iframe = None
    assert not h.panel_present()
    h.wait_panel_gone(timeout=1)
    with pytest.raises(EditorUiTimeout, match="panel iframe to appear"):
        h.wait_panel(timeout=0.2)
    stub.iframe = {"x": 1, "y": 1, "w": 5, "h": 5}
    with pytest.raises(EditorUiTimeout, match="panel iframe to be removed"):
        h.wait_panel_gone(timeout=0.2)
