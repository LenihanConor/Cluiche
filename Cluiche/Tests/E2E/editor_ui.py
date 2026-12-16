"""Sync Chrome DevTools helper for driving the CluicheEditor CEF UI (editor-journey-runner spec, "DevTools helper").

    ui = EditorUi(devtools_port)
    panel = ui.plugin("PluginBrowser")
    panel.click("pb-chip-loaded")

Plug-in panels are cross-origin out-of-process iframes (contentDocument is null), so each plug-in is reached through
its own DevTools target session on the one page websocket. Input.* and screenshots go on the page session.
Elements are found by data-testid only. Every wait is a 50 ms poll with a limit; a timeout raises EditorUiTimeout
naming the test ID and plug-in and carrying a dump of the plug-in DOM.
"""
import base64
import json
import time
import urllib.request

try:
    from websockets.sync.client import connect as ws_connect
except ImportError:  # allow import without websockets installed
    ws_connect = None

POLL_S = 0.05
CALL_TIMEOUT_S = 30.0
DOM_DUMP_LIMIT = 8000

# Each helper expression carries `/*op:NAME*/` and `/*args:JSON*/` markers (stub servers key on them).
_SEL = "const sel=t=>'[data-testid=\"'+String(t).replace(/\\\\/g,'\\\\\\\\').replace(/\"/g,'\\\\\"')+'\"]';"
_JS = {
    "probe": "const e=document.querySelector(sel(a.testid));if(!e)return null;const r=e.getBoundingClientRect();"
             "const s=getComputedStyle(e);return {x:r.x,y:r.y,w:r.width,h:r.height,"
             "visible:r.width>0&&r.height>0&&s.visibility!=='hidden'&&s.display!=='none'};",
    "scroll": "const e=document.querySelector(sel(a.testid));if(e)e.scrollIntoView({block:'center',inline:'center'});return !!e;",
    "focusSelect": "const e=document.querySelector(sel(a.testid));if(!e)return false;e.focus();"
                   "if(typeof e.select==='function')e.select();else document.execCommand('selectAll');return true;",
    "text": "const e=document.querySelector(sel(a.testid));return e?e.textContent:null;",
    "attr": "const e=document.querySelector(sel(a.testid));return e?e.getAttribute(a.name):null;",
    "count": "return document.querySelectorAll('[data-testid^=\"'+String(a.prefix).replace(/\\\\/g,'\\\\\\\\')"
             ".replace(/\"/g,'\\\\\"')+'\"]').length;",
    "dom": "return document.documentElement.outerHTML;",
    "iframeRect": "const f=[...document.querySelectorAll('iframe')].find(f=>f.src===a.src);if(!f)return null;"
                  "const r=f.getBoundingClientRect();return {x:r.x,y:r.y,w:r.width,h:r.height};",
}


class EditorUiTimeout(Exception):
    pass


def _expr(op, args):
    blob = json.dumps(args).replace("*/", "*\\/")
    return (f"/*op:{op}*/ /*args:{blob}*/ (function(a){{{_SEL}{_JS[op]}}})({json.dumps(args)})")


class EditorUi:
    def __init__(self, devtools_port, host="127.0.0.1"):
        if ws_connect is None:
            raise ImportError("websockets package is required: pip install websockets>=12.0")
        self._base = f"http://{host}:{devtools_port}"
        with urllib.request.urlopen(f"{self._base}/json", timeout=10) as r:
            targets = json.load(r)
        pages = [t for t in targets if t.get("type") == "page" and t.get("webSocketDebuggerUrl")]
        if not pages:
            raise RuntimeError(f"no DevTools page target at {self._base}/json")
        self._ws = ws_connect(pages[0]["webSocketDebuggerUrl"], max_size=None)
        self._id = 0
        self._plugins = {}

    def close(self):
        self._ws.close()

    def call(self, method, params=None, session=None):
        self._id += 1
        msg = {"id": self._id, "method": method, "params": params or {}}
        if session:
            msg["sessionId"] = session
        self._ws.send(json.dumps(msg))
        while True:
            reply = json.loads(self._ws.recv(timeout=CALL_TIMEOUT_S))
            if reply.get("id") != self._id or reply.get("sessionId", session) != session:
                continue  # event or another session's reply
            if "error" in reply:
                raise RuntimeError(f"{method}: {reply['error']}")
            return reply.get("result", {})

    def evaluate(self, op, args, session=None):
        r = self.call("Runtime.evaluate", {"expression": _expr(op, args), "returnByValue": True}, session)
        if "exceptionDetails" in r:
            raise RuntimeError(f"{op}: {r['exceptionDetails']}")
        return r.get("result", {}).get("value")

    def plugin(self, plugin_id, index="index.html"):
        """`index` is the panel page under dia://plugins/<id>/ (a vite panel may be 'dist/index.html')."""
        if plugin_id not in self._plugins:
            self._plugins[plugin_id] = PluginHandle(self, plugin_id, index)
        return self._plugins[plugin_id]

    def shell(self):
        """Handle for the editor's own page (toolbar, docking shell): same API as a plug-in handle, no iframe."""
        if "<shell>" not in self._plugins:
            self._plugins["<shell>"] = ShellHandle(self)
        return self._plugins["<shell>"]

    def screenshot(self, path):
        data = self.call("Page.captureScreenshot", {"format": "png"})["data"]
        with open(path, "wb") as f:
            f.write(base64.b64decode(data))


    def plugins_in_use(self):
        return list(self._plugins)


class PluginHandle:
    def __init__(self, ui, plugin_id, index="index.html"):
        self._ui = ui
        self.plugin_id = plugin_id
        self._index = index
        self._session = None
        self._prefix = f"dia://plugins/{plugin_id}/"

    def _sid(self):
        """Attach to the plug-in's iframe target (cached); None if it is not up yet."""
        if self._session:
            return self._session
        infos = self._ui.call("Target.getTargets")["targetInfos"]
        for t in infos:
            if self._prefix in t.get("url", ""):
                self._session = self._ui.call("Target.attachToTarget",
                                              {"targetId": t["targetId"], "flatten": True})["sessionId"]
                return self._session
        return None

    def _eval(self, op, **args):
        sid = self._sid()
        if sid is None:
            return None
        try:
            return self._ui.evaluate(op, args, sid)
        except RuntimeError as e:
            if "Session with given id not found" not in str(e):
                raise
            self._session = None                 # the iframe was reloaded/replaced: re-attach to the new target
            sid = self._sid()
            return None if sid is None else self._ui.evaluate(op, args, sid)

    def _dump(self):
        try:
            dom = self._eval("dom")
        except Exception as e:  # diagnostics must never mask the timeout
            return f"<DOM dump failed: {e}>"
        if dom is None:
            return "<plug-in iframe target not found>"
        return dom if len(dom) <= DOM_DUMP_LIMIT else dom[:DOM_DUMP_LIMIT] + f"... [truncated, {len(dom)} chars]"

    def dom_dump(self):
        """Truncated plug-in DOM text (never raises); used for evidence artifacts."""
        return self._dump()

    def _timeout(self, what, timeout):
        return EditorUiTimeout(f"timed out after {timeout}s waiting for {what} in plug-in '{self.plugin_id}'\n"
                               f"plug-in DOM:\n{self._dump()}")

    def _poll(self, fn, timeout):
        end = time.monotonic() + timeout
        while True:
            v = fn()
            if v:
                return v
            if time.monotonic() >= end:
                return None
            time.sleep(POLL_S)

    def panel_present(self):
        """True while the plug-in's panel iframe element exists on the main page."""
        return self._ui.evaluate("iframeRect", {"src": self._prefix + self._index}) is not None

    def wait_panel(self, timeout=10):
        """Wait for the plug-in's panel iframe to appear on the page."""
        if not self._poll(self.panel_present, timeout):
            raise self._timeout("its panel iframe to appear on the page", timeout)

    def wait_panel_gone(self, timeout=10):
        """Wait for the plug-in's panel iframe to be removed from the page."""
        if not self._poll(lambda: not self.panel_present(), timeout):
            raise self._timeout("its panel iframe to be removed from the page", timeout)

    def wait_for(self, testid, timeout=10):
        if not self._poll(lambda: (self._eval("probe", testid=testid) or {}).get("visible"), timeout):
            raise self._timeout(f"test ID '{testid}' to exist and be visible", timeout)

    def wait_until(self, fn, timeout=10):
        if not self._poll(fn, timeout):
            raise self._timeout(f"condition {getattr(fn, '__name__', fn)!r}", timeout)

    def click(self, testid):
        self.wait_for(testid)
        self._eval("scroll", testid=testid)
        r = self._eval("probe", testid=testid)
        frame = self._ui.evaluate("iframeRect", {"src": self._prefix + self._index})  # fresh before every click
        if frame is None:
            raise self._timeout("its iframe element on the page", 0)
        x = r["x"] + r["w"] / 2 + frame["x"]
        y = r["y"] + r["h"] / 2 + frame["y"]
        mouse = {"x": x, "y": y, "button": "left", "clickCount": 1}
        self._ui.call("Input.dispatchMouseEvent", {"type": "mouseMoved", "x": x, "y": y})
        time.sleep(0.1)
        self._ui.call("Input.dispatchMouseEvent", {"type": "mousePressed", "buttons": 1, **mouse})
        time.sleep(0.05)
        self._ui.call("Input.dispatchMouseEvent", {"type": "mouseReleased", "buttons": 0, **mouse})

    def fill(self, testid, text):
        self.wait_for(testid)
        self._eval("focusSelect", testid=testid)
        self._ui.call("Input.insertText", {"text": text})

    def text(self, testid):
        return self._eval("text", testid=testid)

    def attr(self, testid, name):
        return self._eval("attr", testid=testid, name=name)

    def count(self, testid_prefix):
        return self._eval("count", prefix=testid_prefix) or 0


class ShellHandle(PluginHandle):
    """The main editor page (not a plug-in iframe): elements live on the page session, so no frame offset."""

    def __init__(self, ui):
        super().__init__(ui, "<shell>")

    def _eval(self, op, **args):
        return self._ui.evaluate(op, args)

    def panel_present(self):
        return True

    def click(self, testid):
        self.wait_for(testid)
        self._eval("scroll", testid=testid)
        r = self._eval("probe", testid=testid)
        x = r["x"] + r["w"] / 2
        y = r["y"] + r["h"] / 2
        mouse = {"x": x, "y": y, "button": "left", "clickCount": 1}
        self._ui.call("Input.dispatchMouseEvent", {"type": "mouseMoved", "x": x, "y": y})
        time.sleep(0.1)
        self._ui.call("Input.dispatchMouseEvent", {"type": "mousePressed", "buttons": 1, **mouse})
        time.sleep(0.05)
        self._ui.call("Input.dispatchMouseEvent", {"type": "mouseReleased", "buttons": 0, **mouse})
