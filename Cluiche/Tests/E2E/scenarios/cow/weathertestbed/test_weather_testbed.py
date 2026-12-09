"""CoW WeatherTestbed smoke: the real A4 wire-up boots, the world generates, the weather spins up and the week counter advances.

Verifies by data (cow.worldstep.status, cow.weather.info), not pixels. The stage starts paused, so the scenario sets the
Fastest tier through the GameSpeed debug domain and watches the real tick drive weekly weather steps.
"""
import glob
import json
import math
import os
import time

from client import AutomationError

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
