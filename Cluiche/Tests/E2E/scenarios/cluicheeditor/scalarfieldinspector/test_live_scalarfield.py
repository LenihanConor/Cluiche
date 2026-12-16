"""ScalarField inspector against a live game (EditorAutomation F7 task 6). WEAKER than the other inspector journeys.

No stage publishes `scalarfield.state` (inspector_topic_gaps.json: "No game publishes scalarfield.state"), so the
panel has no field to select and no write panel is reachable. The only real click is the Plugin Browser `pb-load-`
click that loads the inspector. The journey asserts what is true without data: native `scalarfield_inspector.get_state`
reports `connected` with `scalarfield.state` registered but never received, and the panel shows its empty state.
When a stage publishes scalarfield.state, extend this journey to click a field row.
"""
import pytest

import editor_checks
from editor_native import wait_native

PLUGIN = "DiaScalarFieldInspector"
PANEL_DIR = "scalarfieldinspector"                # dia://plugins/scalarfieldinspector/index.html
GET_STATE = "scalarfield_inspector.get_state"

pytestmark = pytest.mark.journey(plugin="scalarfieldinspector", checks=["load_and_register"],
                                 game="cluichetest/DummyStage")


def test_inspector_loads_connected_with_empty_state(editor_client, editor_ui, live_game):
    with editor_checks.check("live_scalarfield"):
        pb = editor_ui.plugin("pluginbrowser")
        with editor_checks.step("load the inspector from the plugin browser UI"):
            pb.wait_for("pb-list", timeout=30)
            pb.wait_for(f"pb-load-{PLUGIN}")
            pb.click(f"pb-load-{PLUGIN}")
            pb.wait_for(f"pb-unload-{PLUGIN}")
            wait_native(editor_client, "plugin_browser.get_available",
                        lambda r: any(p["typeId"] == PLUGIN and p["loaded"] for p in r["plugins"]), timeout=30)

        with editor_checks.step("native state connected, scalarfield.state registered and not received"):
            state = wait_native(editor_client, GET_STATE,
                                lambda r: r.get("connected") is True and "scalarfield.state" in r.get("topics", {}),
                                timeout=30)
            if state["topics"]["scalarfield.state"].get("count", 0) != 0:
                editor_checks.fail("scalarfield.state was received: a game now publishes it, extend this journey "
                                   "to click a field row")

        sf = editor_ui.plugin(PANEL_DIR)
        with editor_checks.step("panel shows its empty state"):
            sf.wait_for("sf-root", timeout=30)
            sf.wait_for("sf-placeholder", timeout=30)
            if sf.count("sf-field-item") != 0:
                editor_checks.fail("a field row exists although no scalarfield.state arrived")
