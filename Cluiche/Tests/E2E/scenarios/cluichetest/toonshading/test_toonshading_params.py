"""ToonShading E2E showcase task 5 (AC 3, Goals 3 and 4): every look parameter is a live attribute, generated from the
sidecars, reachable by name over the sim-hosted commands and shown in the debug panel with no per-technique code.

  cluichetest.toonshading.get      {key?}        -> one attribute {key,value,min,max,default}, or {controls:[...]} for all
  cluichetest.toonshading.set      {key, value}  -> {key, applied, clamped}; clamps to the sidecar range
  cluichetest.toonshading.restore  {key?}        -> back to the stage's starting values
  debug.domain_state {"id": "toonshading"}       -> the panel's slider state (same controls, values follow the commands)
The captured-frame side of AC 3 (a changed attribute changes the next capture, restoring returns it exactly) is the
golden scenario (plan task 7).
"""
import time

_STAGE = "ToonShadingTestStage"
_CHECKPOINT = "test.toon_shading.passed"
_SET = "cluichetest.toonshading.set"
_GET = "cluichetest.toonshading.get"
_RESTORE = "cluichetest.toonshading.restore"


def _panel_controls(c, timeout_s=10.0):
    """The panel state is a demand-driven snapshot: read once to arm publishing, then wait for a newer one."""
    first = c.send_command("debug.domain_state", {"id": "toonshading"})
    base = first.get("simFrame") if not first.get("pending") else None
    deadline = time.time() + timeout_s
    while time.time() < deadline:
        st = c.send_command("debug.domain_state", {"id": "toonshading"})
        if not st.get("pending") and "simFrame" in st and (base is None or st["simFrame"] >= base + 3):
            return {ctrl["key"]: ctrl for ctrl in st["controls"]}, st
        time.sleep(0.1)
    raise AssertionError("no fresh toonshading panel snapshot")


def test_toonshading_params_by_name_and_panel(dia_client):
    c = dia_client
    c.navigate_to(_STAGE)
    result = c.poll_checkpoint(_CHECKPOINT, timeout_s=30.0, expected_stage=_STAGE)
    assert result.get("passed"), f"checkpoint failed: {result}"

    listing = c.send_command(_GET)
    controls = {e["key"]: e for e in listing["controls"]}
    assert len(controls) >= 60, len(controls)
    for key in ("light.bandCount", "hatch.strokeAngle", "ink.widthVariation", "line.softness", "palette.noiseScale",
                "bandGrade.sat2", "grain.strength", "stage.frequency", "stage.inkOn", "stage.grainOn"):
        assert key in controls, key
        e = controls[key]
        assert e["min"] <= e["default"] <= e["max"] and e["value"] == e["default"], e

    # Set by name: the value, and the panel slider, follow.
    original = c.send_command(_GET, {"key": "light.bandCount"})
    assert original["value"] == 3, original
    reply = c.send_command(_SET, {"key": "light.bandCount", "value": 6})
    assert reply["applied"] == 6 and reply["clamped"] is False, reply
    assert c.send_command(_GET, {"key": "light.bandCount"})["value"] == 6
    reply = c.send_command(_SET, {"key": "stage.inkOn", "value": 0})
    assert reply["applied"] == 0, reply
    panel, st = _panel_controls(c)
    assert panel["light.bandCount"]["value"] == 6 and panel["stage.inkOn"]["value"] == 0, st["stats"]
    assert st["stats"]["controls"] == len(controls)

    # Panel command path: the same setScale the sliders send.
    c.send_command("debug.panel_command", {"domain": "toonshading", "cmd": "setScale", "args": {"key": "ink.softness", "value": 2.5}})
    deadline = time.time() + 5.0
    while time.time() < deadline and c.send_command(_GET, {"key": "ink.softness"})["value"] != 2.5:
        time.sleep(0.1)
    assert c.send_command(_GET, {"key": "ink.softness"})["value"] == 2.5

    # Out of range clamps; unknown key is an error and changes nothing.
    reply = c.send_command(_SET, {"key": "light.banding", "value": 7})
    assert reply["applied"] == 1.0 and reply["clamped"] is True, reply
    assert "error" in c.send_command(_SET, {"key": "light.nonsense", "value": 1})
    assert "error" in c.send_command(_SET, {"key": "light.banding"})

    # Restore returns every value to where the stage started.
    c.send_command(_RESTORE)
    after = {e["key"]: e["value"] for e in c.send_command(_GET)["controls"]}
    assert after == {k: e["default"] for k, e in controls.items()}
