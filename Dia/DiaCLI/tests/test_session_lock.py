"""Session lock: one dia build/run at a time per repo; others wait, then time out with a clear message."""
import json
import os
import subprocess
import sys
import threading
import time

import pytest

from dia_cli.utils import session_lock as sl


@pytest.fixture(autouse=True)
def _clean_env(monkeypatch):
    monkeypatch.delenv(sl.HELD_ENV, raising=False)
    monkeypatch.delenv(sl.TIMEOUT_ENV, raising=False)


def _lock_file(root):
    return sl.lock_path(root)


def test_acquire_and_release_removes_file(tmp_path):
    with sl.session_lock(tmp_path, "dia run x", echo=lambda m: None):
        data = json.loads(_lock_file(tmp_path).read_text())
        assert data["pid"] == os.getpid()
        assert data["command"] == "dia run x"
    assert not _lock_file(tmp_path).exists()


def test_release_on_exception(tmp_path):
    with pytest.raises(RuntimeError):
        with sl.session_lock(tmp_path, "c", echo=lambda m: None):
            raise RuntimeError("boom")
    assert not _lock_file(tmp_path).exists()


def test_nested_acquire_is_a_noop(tmp_path):
    with sl.session_lock(tmp_path, "outer", echo=lambda m: None):
        with sl.session_lock(tmp_path, "inner", echo=lambda m: None):
            pass
        # inner exit must not release the outer lock
        assert _lock_file(tmp_path).exists()
    assert not _lock_file(tmp_path).exists()


def test_held_env_is_set_inside_and_restored(tmp_path):
    with sl.session_lock(tmp_path, "c", echo=lambda m: None):
        assert os.environ.get(sl.HELD_ENV)
    assert sl.HELD_ENV not in os.environ


def _live_foreign_pid():
    """A real, running process that is not us (its lock must count as live)."""
    return subprocess.Popen([sys.executable, "-c", "import time; time.sleep(60)"])


def _write_lock(root, pid, command="dia run googletest"):
    p = _lock_file(root)
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(json.dumps({"pid": pid, "command": command, "started": time.time()}))


def test_waits_then_times_out_with_message(tmp_path):
    other = _live_foreign_pid()
    try:
        _write_lock(tmp_path, other.pid)
        msgs = []
        with pytest.raises(sl.SessionLockTimeout) as ei:
            with sl.session_lock(tmp_path, "dia run y", timeout=0.4, poll=0.05, echo=msgs.append):
                pass
        text = "\n".join(msgs)
        assert "Waiting" in text and "dia run googletest" in text and str(other.pid) in text
        assert "not an error" in text.lower()
        assert "tell the user" in str(ei.value).lower()
        assert DIA_TIMEOUT_HINT in str(ei.value)
        # the foreign lock is untouched
        assert json.loads(_lock_file(tmp_path).read_text())["pid"] == other.pid
    finally:
        other.kill()
        other.wait()


DIA_TIMEOUT_HINT = sl.TIMEOUT_ENV


def test_acquires_when_holder_releases(tmp_path):
    other = _live_foreign_pid()
    try:
        _write_lock(tmp_path, other.pid)

        def release():
            time.sleep(0.3)
            _lock_file(tmp_path).unlink()

        threading.Thread(target=release).start()
        with sl.session_lock(tmp_path, "dia run y", timeout=5, poll=0.05, echo=lambda m: None):
            assert json.loads(_lock_file(tmp_path).read_text())["pid"] == os.getpid()
    finally:
        other.kill()
        other.wait()


def test_stale_lock_from_dead_pid_is_taken_over(tmp_path):
    dead = subprocess.Popen([sys.executable, "-c", "pass"])
    dead.wait()
    _write_lock(tmp_path, dead.pid)
    msgs = []
    with sl.session_lock(tmp_path, "dia run y", timeout=1, poll=0.05, echo=msgs.append):
        assert json.loads(_lock_file(tmp_path).read_text())["pid"] == os.getpid()
    assert any("stale" in m.lower() for m in msgs)


def test_corrupt_lock_file_is_treated_as_stale(tmp_path):
    p = _lock_file(tmp_path)
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text("{not json")
    with sl.session_lock(tmp_path, "c", timeout=1, poll=0.05, echo=lambda m: None):
        pass


def test_timeout_default_is_ten_minutes_and_env_overrides(monkeypatch):
    assert sl.resolve_timeout(None) == 600
    monkeypatch.setenv(sl.TIMEOUT_ENV, "1800")
    assert sl.resolve_timeout(None) == 1800
    monkeypatch.setenv(sl.TIMEOUT_ENV, "junk")
    assert sl.resolve_timeout(None) == 600
    assert sl.resolve_timeout(5) == 5


def test_pid_alive():
    assert sl.pid_alive(os.getpid())
    p = subprocess.Popen([sys.executable, "-c", "pass"])
    p.wait()
    assert not sl.pid_alive(p.pid)
