"""CoW WeatherTestbed guided scenarios (scenarios-and-walkthrough plan rows 16, 18, 19, 23).

The stage hosts the scenario host: it loads the fourteen shipped scenarios against the real command export, registers
cow.scenario.list / run / walk, runs a scenario's setup through the real sim-hosted handlers (SimQueryHost::Execute), and a
walkthrough step switches the shared view's layer and overlays. Verified by data (the command replies and the status reply's
`scenarios` and `view` blocks), not by looking at pixels.
"""
import time

import sys
from pathlib import Path

from client import AutomationError

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_ready  # noqa: E402

_STAGE = "WeatherTestbed"
_TIMEOUT_S = 90.0
_SCENARIO = "weather_testbed_p_coastal_storm"   # coast_range (the stage default world), one setup line, two walkthrough steps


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
    raise AssertionError(f"{what} not reached within {_TIMEOUT_S}s (last={str(last)[:600]})")


def _status(c):
    return c.send_command("cow.weathertestbed.status")


def _scenarios(c):
    return _status(c).get("scenarios") or {}


def _active_layer(c):
    return (_status(c).get("view") or {}).get("activeLayer", "")


def _overlay_enabled(c, suffix):
    for o in (_status(c).get("view") or {}).get("overlays", []):
        if o["id"].endswith(suffix):
            return o["enabled"]
    raise AssertionError(f"no overlay ending in {suffix}")


def test_the_shipped_scenarios_load_against_the_real_export_and_run_through_the_real_handlers(dia_client):
    c = dia_client
    c.navigate_to(_STAGE, timeout_s=30.0)
    try:
        world_ready.wait_world_ready(c)
        # Loaded against the REAL export: the library waits for the weather commands, then validates every file.
        s = _poll(c, lambda: _scenarios(c), lambda v: v.get("loaded") is True, "the scenario library loaded")
        assert s["vocabulary"] is True, s
        assert s["scenarios"] == 14 and s["rejected"] == 0, s

        listing = world_ready.send_with_retry(c, "cow.scenario.list")
        assert listing["success"] is True and listing["degraded"] is False, listing
        assert len(listing["scenarios"]) == 14, listing

        # The world must be ready before a run (the scenario's world is the stage default, so no reload happens).
        _poll(c, lambda: _status(c), lambda v: v.get("bundleState") == "Ready", "the world bundle ready")
        base_layer = _poll(c, lambda: _active_layer(c), lambda l: l.startswith("weather."), "the view showing a weather layer")

        # An unknown id is refused naming the field and changes nothing.
        bad = c.send_command("cow.scenario.run", {"id": "no_such_scenario"})
        assert bad["success"] is False and "id" in bad["error"], bad

        # Run: the real load_preset handler accepts the setup line (a refusal would leave SetupFailed with its reason).
        r = world_ready.send_with_retry(c, "cow.scenario.run", {"id": _SCENARIO})
        assert r["success"] is True, r
        run = _poll(c, lambda: _scenarios(c).get("run", {}), lambda v: v.get("state") in ("Ready", "Running", "SetupFailed"),
                    "the scenario run settled")
        assert run["state"] in ("Ready", "Running"), run
        assert run["scenario"] == _SCENARIO and run["stepCount"] == 2, run
        assert "coastal storm" in run["watch"].lower(), run

        # Walkthrough: step 1 = pressure layer + wind overlay; step 2 = precipitation layer, wind off.
        w1 = c.send_command("cow.scenario.walk", {"action": "next"})
        assert w1["success"] is True and w1["step"] == 0, w1
        assert _active_layer(c) == "weather.pressure", _status(c).get("view")
        assert _overlay_enabled(c, "wind") is True
        w2 = c.send_command("cow.scenario.walk", {"action": "next"})
        assert w2["success"] is True and w2["step"] == 1, w2
        assert _active_layer(c) == "weather.precipitation", _status(c).get("view")
        assert _overlay_enabled(c, "wind") is False

        # Stop: the stage defaults come back.
        stopped = c.send_command("cow.scenario.run", {"action": "stop"})
        assert stopped["success"] is True and stopped["state"] == "Idle", stopped
        assert _active_layer(c) == base_layer, (base_layer, _active_layer(c))
        assert _overlay_enabled(c, "wind") is True   # the view's default
    finally:
        c.abort_stage()
        c.navigate_to("Boot", timeout_s=30.0)
