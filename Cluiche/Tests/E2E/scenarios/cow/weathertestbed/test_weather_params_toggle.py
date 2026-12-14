"""Living Weather row 10c: a bool weather parameter set false and then back to true applies both times in the live game.

The showcase used to work around a reported defect (after `cow.weather.params set storm.genesis_enabled false`, setting it back
to true never applied and `get` kept showing false). This pins the live behaviour: set, step one weekly step, read it back.
"""
import time

import pytest

from client import AutomationError

_STAGE = "WeatherTestbed"
_BUNDLE = "coast_range"
_KEY = "storm.genesis_enabled"
_TIMEOUT_S = 120.0
_WEEK_TIMEOUT_S = 90.0


def _poll(fn, ok, what, timeout_s=_TIMEOUT_S, interval=0.1):
    deadline = time.time() + timeout_s
    last = None
    while time.time() < deadline:
        try:
            last = fn()
            if ok(last):
                return last
        except (AutomationError, TimeoutError) as e:
            last = str(e)
        time.sleep(interval)
    raise AssertionError(f"{what} not reached within {timeout_s}s (last={str(last)[:400]})")


def _applies(c):
    return c.send_command("cow.worldstep.status")["applies"]


def _step_one_week(c):
    base = _applies(c)
    r = c.send_command("debug.panel_command", {"domain": "GameSpeed", "cmd": "step", "args": {"days": 7}})
    assert r.get("success") is True, r
    _poll(lambda: _applies(c), lambda a: a >= base + 1, "one weekly step committed", timeout_s=_WEEK_TIMEOUT_S)


def _get(c):
    r = c.send_command("cow.weather.params", {"action": "get", "key": _KEY})
    assert r.get("success") is True, r
    return r["value"]


def _set(c, value):
    r = c.send_command("cow.weather.params", {"action": "set", "key": _KEY, "value": value})
    assert r.get("success") is True, r


def _ready(c):
    _poll(lambda: c.send_command("cow.world.status"),
          lambda s: s.get("loadState") == "idle" and s.get("bundle") == _BUNDLE, "bundle loaded", interval=0.25)
    _poll(lambda: c.send_command("cow.worldstep.status"), lambda s: s.get("ready") is True, "weather stage ready", interval=0.25)
    r = c.send_command("debug.panel_command", {"domain": "GameSpeed", "cmd": "setScale", "args": {"key": "speed", "value": 0}})
    assert r.get("success") is True, r
    _poll(lambda: c.send_command("debug.domain_state", {"id": "GameSpeed"})["stats"], lambda s: s.get("paused") is True, "clock paused")


def test_bool_param_set_false_then_true_applies_each_time(dia_client):
    c = dia_client
    c.navigate_to(_STAGE, timeout_s=30.0)
    try:
        _ready(c)
        assert _get(c) is True                       # the shipped default
        _set(c, False)
        _step_one_week(c)
        assert _get(c) is False, "set false did not apply at the next step"
        _set(c, True)
        _step_one_week(c)
        assert _get(c) is True, "set back to true did not apply at the next step"
        _set(c, False)
        _set(c, True)                                # both inside one step window: the later one wins
        _step_one_week(c)
        assert _get(c) is True, "false then true inside one window did not end true"
    finally:
        c.abort_stage()
        c.navigate_to("Boot", timeout_s=30.0)


def test_bool_param_set_false_then_true_survives_a_bundle_reload(dia_client):
    c = dia_client
    c.navigate_to(_STAGE, timeout_s=30.0)
    try:
        _ready(c)
        _set(c, False)
        _step_one_week(c)
        assert _get(c) is False
        c.send_command("cow.world.bundle.load", {"id": _BUNDLE})
        _ready(c)
        before = _get(c)                             # live tweaks may survive a world reload; either value is legal here
        _set(c, not before)
        _step_one_week(c)
        assert _get(c) is (not before), "set after a bundle reload did not apply"
        _set(c, before)
        _step_one_week(c)
        assert _get(c) is before, "set back after a reload did not apply"
    finally:
        c.abort_stage()
        c.navigate_to("Boot", timeout_s=30.0)
