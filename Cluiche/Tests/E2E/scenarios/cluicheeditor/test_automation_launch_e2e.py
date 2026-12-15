"""CluicheEditor automation launch (automation-launch.md): AC1-AC3, AC5, AC6, AC8, AC10.

Launches the real editor through `dia launch cluicheeditor --automation ...`; build and deploy it first
(`dia pipeline --target cluicheeditor --config Both`). Config list: EDITOR_E2E_CONFIGS (default "Debug,Release").
"""
import hashlib
import json
import os
import socket
import subprocess
import time
import urllib.request

import pytest

from editor_process import EDITOR_OUT, REPO_ROOT

CONFIGS = [c for c in os.environ.get("EDITOR_E2E_CONFIGS", "Debug,Release").split(",") if c]


def _exe_dir(config):
    return REPO_ROOT / "Cluiche" / "bin" / "CluicheEditor" / config / "x64"


def _state_files(config):
    d = _exe_dir(config)
    return [EDITOR_OUT / ".memory.json",
            d / "assets" / "configs" / "editor-layout.json",
            d / "assets" / "configs" / "editor.cluicheproj"]


def _digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest() if path.exists() else None


def _devtools_pages(port):
    with urllib.request.urlopen(f"http://127.0.0.1:{port}/json", timeout=10) as r:
        return json.loads(r.read().decode("utf-8"))


@pytest.mark.parametrize("config", CONFIGS)
def test_ready_line_ports_match_and_devtools_and_gateway_are_up(editors, config):
    """AC1, AC2, AC3: one DIA_READY with matching ports; DevTools lists pages; DiaClient connects first try."""
    from client import DiaClient
    ed = editors(config=config).start()
    ready = ed.wait_ready()

    assert ready["app"] == "CluicheEditor"
    assert ready["gateway_port"] == ed.gateway_port
    assert ready["devtools_port"] == ed.devtools_port
    assert ready["session"]
    assert ready["pid"] > 0
    time.sleep(1.0)
    assert len(ed.ready_lines()) == 1, ed.ready_lines()          # printed exactly once

    pages = _devtools_pages(ed.devtools_port)
    assert any(p.get("type") == "page" for p in pages), pages

    client = DiaClient(port=ed.gateway_port)
    client.connect(timeout=0.5)                                  # one attempt window: no retry needed
    client.disconnect()
    ed.quit()


def test_two_editors_run_side_by_side(editors):
    """AC5: different ports and cache folders, both ready at once."""
    a = editors(config=CONFIGS[0]).start()
    b = editors(config=CONFIGS[0], extra_env={"DIA_SESSION_LOCK_HELD": "1"}).start()
    ra, rb = a.wait_ready(), b.wait_ready()
    assert ra["pid"] != rb["pid"]
    assert ra["gateway_port"] != rb["gateway_port"]
    assert _devtools_pages(a.devtools_port) and _devtools_pages(b.devtools_port)
    a.quit()
    b.quit()


def test_automation_run_leaves_saved_state_byte_identical(editors):
    """AC6: .memory.json, the saved layout and editor_state are untouched by an automation run."""
    config = CONFIGS[0]
    before = {p: _digest(p) for p in _state_files(config)}
    ed = editors(config=config).start()
    ed.wait_ready()
    ed.quit()
    after = {p: _digest(p) for p in _state_files(config)}
    assert after == before


def test_startup_failure_prints_dia_failed_exits_nonzero_and_logs_reason(editors):
    """AC8, AC10: gateway port already taken -> DIA_FAILED, non-zero exit, reason in the session log."""
    with socket.socket() as blocker:
        blocker.bind(("127.0.0.1", 0))
        blocker.listen(1)
        port = blocker.getsockname()[1]
        started = time.time()
        ed = editors(config=CONFIGS[0], gateway_port=port).start()
        line = ed.wait_line()
        assert line.startswith("DIA_FAILED "), line
        payload = json.loads(line[len("DIA_FAILED "):])
        assert payload["app"] == "CluicheEditor" and payload["reason"]
        assert ed.proc.wait(timeout=60) != 0
        assert len(ed.ready_lines()) == 1

    sessions = [d for d in (EDITOR_OUT / "sessions").iterdir() if d.is_dir() and d.stat().st_mtime >= started - 2]
    assert sessions, "no session folder for the failed run"
    newest = max(sessions, key=lambda d: d.stat().st_mtime)
    assert "start-up failed" in (newest / "log.jsonl").read_text(encoding="utf-8", errors="replace")
