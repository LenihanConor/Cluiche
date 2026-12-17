"""Implicit log-error scan is scoped to the session logs of the processes THIS run started (no editor needed).

Ownership: a started process names its own session in the file we capture from it (editor ready.txt:
DIA_READY {"session": ...}; game stdout: "Session started: <id>"). Foreign sessions are never scanned.
"""
import json
import sys
import types
import warnings
from pathlib import Path

import pytest

E2E_DIR = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(E2E_DIR))

import plugin  # noqa: E402

PLAN = {"app": "cluicheeditor"}


def _entry(level, msg):
    return json.dumps({"level": level, "msg": msg})


def _make_session(root, name, lines):
    d = root / "Cluiche" / "out" / "CluicheEditor" / "sessions" / name
    d.mkdir(parents=True)
    (d / "log.jsonl").write_text("\n".join(lines) + "\n", encoding="utf-8")
    return d


def _ready(tmp_path, session):
    p = tmp_path / "ready.txt"
    p.write_text('DIA_READY {"app":"CluicheEditor","pid":1,"session":"%s"}\n' % session, encoding="utf-8")
    return p


def _stdout(tmp_path, session):
    p = tmp_path / "game_stdout.log"
    p.write_text("[INFO][Observation] Session started: %s\n" % session, encoding="utf-8")
    return p


def _config(tmp_path, sources):
    return types.SimpleNamespace(_dia_repo_root=tmp_path, _dia_owned_sources=list(sources))


@pytest.fixture(autouse=True)
def _reset_warned(monkeypatch):
    monkeypatch.setattr(plugin, "_fallback_warned", False, raising=False)


def test_foreign_newer_session_error_is_ignored(tmp_path):
    _make_session(tmp_path, "20260101-000001-aaaa", [_entry("info", "ours")])
    _make_session(tmp_path, "20260101-000009-ffff", [_entry("error", "foreign boom")])
    cfg = _config(tmp_path, [_ready(tmp_path, "20260101-000001-aaaa")])
    errors, locked = plugin._scan_log(cfg, PLAN)
    assert errors == [] and locked is False


def test_own_session_error_is_reported(tmp_path):
    _make_session(tmp_path, "20260101-000001-aaaa", [_entry("error", "own boom")])
    _make_session(tmp_path, "20260101-000009-ffff", [_entry("error", "foreign boom")])
    cfg = _config(tmp_path, [_ready(tmp_path, "20260101-000001-aaaa")])
    errors, _ = plugin._scan_log(cfg, PLAN)
    assert errors == ["own boom"]


def test_hwm_uses_own_file_line_count(tmp_path):
    _make_session(tmp_path, "20260101-000001-aaaa", [_entry("info", "a")] * 3)
    _make_session(tmp_path, "20260101-000009-ffff", [_entry("info", "f")] * 50)
    cfg = _config(tmp_path, [_ready(tmp_path, "20260101-000001-aaaa")])
    assert plugin._count_log_lines(cfg, PLAN) == 3


def test_hwm_skips_lines_already_in_own_log(tmp_path):
    d = _make_session(tmp_path, "20260101-000001-aaaa", [_entry("error", "old")])
    cfg = _config(tmp_path, [_ready(tmp_path, "20260101-000001-aaaa")])
    mark = plugin._count_log_lines(cfg, PLAN)
    with (d / "log.jsonl").open("a", encoding="utf-8") as f:
        f.write(_entry("error", "new") + "\n")
    errors, _ = plugin._scan_log(cfg, PLAN, skip_lines=mark)
    assert errors == ["new"]


def test_unidentifiable_owner_falls_back_to_newest_with_warning(tmp_path):
    _make_session(tmp_path, "20260101-000001-aaaa", [_entry("info", "x")])
    _make_session(tmp_path, "20260101-000009-ffff", [_entry("error", "newest boom")])
    cfg = _config(tmp_path, [])
    with pytest.warns(RuntimeWarning, match="newest"):
        errors, _ = plugin._scan_log(cfg, PLAN)
    assert errors == ["newest boom"]
    with warnings.catch_warnings():
        warnings.simplefilter("error")  # second call must not warn again
        plugin._scan_log(cfg, PLAN)


def test_source_without_session_yet_falls_back_with_warning(tmp_path):
    _make_session(tmp_path, "20260101-000001-aaaa", [_entry("error", "newest boom")])
    empty = tmp_path / "ready.txt"
    empty.write_text("", encoding="utf-8")
    cfg = _config(tmp_path, [empty])
    with pytest.warns(RuntimeWarning):
        errors, _ = plugin._scan_log(cfg, PLAN)
    assert errors == ["newest boom"]


def test_foreign_folder_created_after_spawn_is_ignored_at_finish(tmp_path):
    _make_session(tmp_path, "20260101-000001-aaaa", [_entry("info", "ours")])
    cfg = _config(tmp_path, [_ready(tmp_path, "20260101-000001-aaaa")])
    mark = plugin._count_log_lines(cfg, PLAN)
    _make_session(tmp_path, "20260101-000002-bbbb", [_entry("error", "late foreign")])
    cfg._dia_deferred_log_scans = [("t::x", mark)]
    assert plugin._collect_log_errors(cfg, PLAN, skip_lines=mark) == []


def test_editor_and_live_game_each_scan_their_own_log(tmp_path):
    _make_session(tmp_path, "20260101-000001-aaaa", [_entry("error", "editor boom")])
    _make_session(tmp_path, "20260101-000002-bbbb", [_entry("error", "game boom")])
    _make_session(tmp_path, "20260101-000009-ffff", [_entry("error", "foreign boom")])
    (tmp_path / "g").mkdir()
    cfg = _config(tmp_path, [_ready(tmp_path, "20260101-000001-aaaa"), _stdout(tmp_path / "g", "20260101-000002-bbbb")])
    errors, _ = plugin._scan_log(cfg, PLAN)
    assert sorted(errors) == ["editor boom", "game boom"]


def test_session_id_parsing():
    assert plugin._session_id_from_text('DIA_READY {"session":"S-1","pid":2}') == "S-1"
    assert plugin._session_id_from_text("[INFO][Observation] Session started: S-2\n") == "S-2"
    assert plugin._session_id_from_text("nothing here") is None
