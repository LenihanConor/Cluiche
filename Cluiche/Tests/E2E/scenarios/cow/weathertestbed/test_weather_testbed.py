"""CoW WeatherTestbed smoke: the real A4 wire-up boots, the world generates, the weather spins up and the week counter advances.

Verifies by data (cow.worldstep.status, cow.weather.info), not pixels. The stage starts paused, so the scenario sets the
Fastest tier through the GameSpeed debug domain and watches the real tick drive weekly weather steps.
"""
import glob
import json
import math
import os
import time

import sys
from pathlib import Path

from client import AutomationError

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_ready  # noqa: E402

_STAGE = "WeatherTestbed"
_TIMEOUT_S = 90.0


def _poll(c, fn, ok, what):
    deadline = time.time() + _TIMEOUT_S
    last = None
    while time.time() < deadline:
        try:
            last = fn()
            if ok(last):
                return last
        except AutomationError as e:
            last = str(e)   # sim-hosted commands register once the module has started
        time.sleep(0.25)
    raise AssertionError(f"{what} not reached within {_TIMEOUT_S}s (last={str(last)[:400]})")


def test_weather_testbed_boots_spins_up_and_advances(dia_client):
    c = dia_client
    c.navigate_to(_STAGE, timeout_s=30.0)

    gen = _poll(c, lambda: c.send_command("cow.worldgen.status"), lambda s: s.get("state") in ("Complete", "Failed"), "world generation")
    assert gen["state"] == "Complete", gen

    # The bundle's own world must have landed too: the auto-generated first world spins up before a baked bundle import
    # adopts its world, and the import resets the weather and pauses the game.
    world_ready.wait_world_ready(c)
    st = _poll(c, lambda: c.send_command("cow.worldstep.status"), lambda s: s.get("ready") is True, "weather stage ready (spin-up complete)")
    print("worldstep.status:", json.dumps(st)[:600])

    info0 = c.send_command("cow.weather.info", {"what": "memory"})
    print("weather.info memory (ready):", json.dumps(info0)[:600])
    assert info0["cell_count"] > 0 and info0["committed_bytes"] > 0, info0
    assert info0["baseline_provider"] == "table", info0   # no A1 present: Degraded health is expected

    try:
        # Real tick: the game-speed controller publishes SimulationTick; WorldStepModule steps the weather every 7th day.
        # Poll against a baseline taken before the speed change (the week counter wraps at 52, so absolute values mislead)
        # and wait for the data to arrive instead of sleeping a fixed window.
        base_status = c.send_command("cow.worldstep.status")
        base_week = c.send_command("cow.weather.info", {"what": "memory"})["week"]
        base_applies = base_status["applies"]
        r = c.send_command("debug.panel_command", {"domain": "GameSpeed", "cmd": "setScale", "args": {"key": "speed", "value": 4}})
        print("set speed fastest:", r)

        samples = []
        t0 = time.time()

        def _advanced():
            s = c.send_command("cow.worldstep.status")
            i = c.send_command("cow.weather.info", {"what": "memory"})
            samples.append((round(time.time() - t0, 1), s["latestDay"], s["applies"], i["week"], c.get_metric("cow.gamespeed.tier")))
            return s["applies"] - base_applies, i["week"]

        try:
            applied, week = _poll(c, _advanced, lambda v: isinstance(v, tuple) and v[0] >= 2, "two weekly steps applied after speed change")
        except AssertionError as e:
            health = c.send_command("cow.worldstep.status")
            raise AssertionError(f"{e}; baseline applies={base_applies} week={base_week}; samples={samples[-6:]}; status={json.dumps(health)[:400]}") from None
        print("samples (t, latestDay, applies, week, tier):", samples[-6:])
        assert samples[-1][4] >= 1, samples[-1]                         # the tier change took effect (stage starts at tier 0)
        assert (week - base_week) % 52 >= 1, (base_week, week)          # the committed week moved (modulo the year wrap)
    finally:
        c.abort_stage()
        c.navigate_to("Boot", timeout_s=30.0)


# ---- smoke: command stepping in both modes, then a clean exit (plan row 23, AC 25) ---------------------------------

def _set_speed(c, tier):
    c.send_command("debug.panel_command", {"domain": "GameSpeed", "cmd": "setScale", "args": {"key": "speed", "value": tier}})


def _sync_step(c):
    """Kicks one Sync step by command and checks it committed (applies +1)."""
    base = c.send_command("cow.worldstep.status")["applies"]
    r = c.send_command("cow.worldstep.step", {"action": "kick"})
    assert r.get("success") is True and r.get("mode") == "sync", r
    assert c.send_command("cow.worldstep.status")["applies"] == base + 1


def _to_sync_when_idle(c, timeout_s=_TIMEOUT_S):
    """Tight-retries the switch back to Sync until it lands in the idle window (the mode refuses a change mid-step).

    A deferred step applies when its tick arrives and the next week is kicked on the module's update of that same tick, so the
    only idle moment is between the two and it exists only while the clock runs. The probe is therefore the set_mode command
    itself, issued back to back (no sleeps, so no frames are skipped) within the overall deadline."""
    deadline = time.time() + timeout_s
    last = None
    while time.time() < deadline:
        try:
            last = c.send_command("cow.worldstep.step", {"action": "set_mode", "mode": "sync"})
            if last.get("success") is True:
                return last
        except AutomationError as e:
            last = str(e)
    raise AssertionError(f"switch back to Sync (idle window) not reached within {timeout_s}s (last={str(last)[:400]})")


def _deferred_week_then_back_to_sync(c):
    """Switches to Deferred, runs the clock until the first deferred kick has committed a week, then pauses it and switches
    back to Sync. The mode is reset to Sync in a finally so a failure never leaves WorldStep deferred for the next test."""
    r = c.send_command("cow.worldstep.step", {"action": "set_mode", "mode": "deferred"})
    assert r.get("success") is True and r.get("mode") == "deferred", r
    base = c.send_command("cow.worldstep.status")["applies"]
    back = None
    try:
        _set_speed(c, 4)
        _poll(c, lambda: c.send_command("cow.worldstep.status"), lambda s: s["applies"] > base and s["mode"] == "deferred",
              "a deferred week committed")
        back = _to_sync_when_idle(c)
    finally:
        if back is None:
            try:
                _to_sync_when_idle(c, timeout_s=20.0)   # one last attempt with the clock still running, so a failure never leaves Deferred behind
            except (AssertionError, AutomationError):
                pass
        _set_speed(c, 0)
    assert back["mode"] == "sync", back


def test_weather_testbed_smoke_steps_in_both_modes(dia_client):
    c = dia_client
    c.navigate_to(_STAGE, timeout_s=30.0)
    try:
        world = world_ready.wait_world_ready(c)
        assert world["bundle"] == "coast_range", world                      # AC 4: the default bundle, no manual step
        assert c.send_command("cow.worldstep.status")["mode"] == "sync"     # AC 12: Sync is the default

        start = c.send_command("cow.worldstep.status")["applies"]
        for _ in range(4):                                                  # four weeks stepped by command in Sync
            _sync_step(c)
        assert c.send_command("cow.worldstep.status")["applies"] >= start + 4
        _deferred_week_then_back_to_sync(c)
        _sync_step(c)                                                       # Sync still steps after the round trip
    finally:
        c.abort_stage()
        c.navigate_to("Boot", timeout_s=30.0)

    # Error-level log lines fail the test in plugin.py's teardown scan; Degraded health is expected (no ecology).
