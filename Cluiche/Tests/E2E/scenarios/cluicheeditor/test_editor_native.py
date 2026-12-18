"""Unit tests for editor_native (wait_native, KeepAlive) against a fake DiaClient. No editor, no DiaCLI."""
import threading

import pytest

from editor_native import KeepAlive, NativeWaitTimeout, wait_native


class FakeClient:
    def __init__(self, script):
        self.script = list(script)  # values, or Exception instances to raise
        self.calls = []
        self.called = threading.Event()
        self.target_calls = 0

    def send_command(self, command, params=None, timeout=30.0):
        self.calls.append(command)
        if len(self.calls) >= self.target_calls:
            self.called.set()
        item = self.script.pop(0) if len(self.script) > 1 else self.script[0]
        if isinstance(item, Exception):
            raise item
        return item


def test_retries_until_predicate_and_returns_match():
    c = FakeClient([{"n": 0}, {"n": 1}, {"n": 2}])
    assert wait_native(c, "x.cmd", lambda r: r["n"] == 2, timeout=2) == {"n": 2}
    assert c.calls == ["x.cmd"] * 3


def test_exceptions_are_retried_until_success():
    c = FakeClient([RuntimeError("boom"), {"ok": True}])
    assert wait_native(c, "x.cmd", lambda r: r.get("ok"), timeout=2) == {"ok": True}


def test_timeout_message_has_command_and_last_value():
    c = FakeClient([{"state": "loading"}])
    with pytest.raises(NativeWaitTimeout) as e:
        wait_native(c, "x.cmd", lambda r: False, timeout=0.2)
    assert "x.cmd" in str(e.value) and "loading" in str(e.value)


def test_timeout_message_has_last_exception():
    c = FakeClient([RuntimeError("no such command")])
    with pytest.raises(NativeWaitTimeout) as e:
        wait_native(c, "x.cmd", lambda r: True, timeout=0.2)
    assert "x.cmd" in str(e.value) and "no such command" in str(e.value)


def test_keepalive_sends_on_interval():
    c = FakeClient([{}])
    c.target_calls = 3
    with KeepAlive(c, interval=0.02):
        assert c.called.wait(2)
    assert set(c.calls) == {"dia.automation.list_checkpoints"}


def test_keepalive_stops_on_close():
    c = FakeClient([{}])
    ka = KeepAlive(c, interval=0.02)
    ka.start()
    assert c.called.wait(2)
    ka.stop()
    assert not ka._thread.is_alive()
    n = len(c.calls)
    threading.Event().wait(0.1)
    assert len(c.calls) == n


def test_keepalive_stop_is_prompt_with_long_interval():
    import time
    c = FakeClient([{}])
    ka = KeepAlive(c, interval=60)
    ka.start()
    t = time.monotonic()
    ka.stop()
    assert time.monotonic() - t < 1.0


def test_keepalive_survives_client_errors():
    c = FakeClient([RuntimeError("down")])
    c.target_calls = 3
    with KeepAlive(c, interval=0.02):
        assert c.called.wait(2)
    assert len(c.calls) >= 3
