"""WeatherTestbed `scenario=<id>` launch parameter E2E: launching the stage with a scenario preset runs that scenario.

Launch parameters are launch presets (`--stage S --preset P`); each scenario preset carries `scenario: <id>` in the module
override, and the scenario host runs it once its library has loaded. Verified by the status reply's `scenarios` block.
"""
import shutil
import subprocess
import time

from client import AutomationError, DiaClient

_STAGE = "WeatherTestbed"
_PORT = 9002
_TIMEOUT_S = 90.0


def _poll(fn, ok, what):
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


def _run(preset):
    dia = shutil.which("dia")
    assert dia, "'dia' not on PATH"
    args = [dia, "launch", "cow", "--stage", _STAGE] + (["--preset", preset] if preset else [])
    proc = subprocess.Popen(args, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    client = DiaClient(port=_PORT)
    try:
        client.connect(timeout=_TIMEOUT_S)
        yield client
    finally:
        try:
            client.quit()
            client.disconnect()
            proc.wait(timeout=10)
        except Exception:
            pass
        if proc.poll() is None:
            proc.kill()
            proc.wait()


def _scenarios(c):
    return c.send_command("cow.weathertestbed.status").get("scenarios") or {}


def test_scenario_preset_runs_that_scenario_at_launch():
    for c in _run("scenario-coastal-storm"):
        s = _poll(lambda: _scenarios(c), lambda v: v.get("run", {}).get("scenario") == "weather_testbed_p_coastal_storm",
                  "the launch scenario running")
        assert s["launch_scenario"] == "weather_testbed_p_coastal_storm", s
        assert s["run"]["state"] in ("SettingUp", "Ready", "Running", "LoadingWorld"), s


def test_stage_without_scenario_preset_runs_nothing():
    for c in _run(None):
        s = _poll(lambda: _scenarios(c), lambda v: v.get("loaded") is True, "the scenario library loaded")
        assert "launch_scenario" not in s, s
        assert s["run"]["state"] == "Idle", s
