"""Perf inspector against a live game (EditorAutomation F7 task 5).

The `live_game` fixture starts CluicheTest on DummyStage (no stage-specific data is needed: the debug server publishes
`perf.timing` at 10 Hz on every stage while a client is subscribed) and connects the editor to it. The journey loads
the inspector through the Plugin Browser UI, waits on native `perf_inspector.get_state` for `perf.timing`, then clicks
the Workers tab.

Wiring proof only. The active tab is UI-only state (no native tab state), so the click is asserted on the DOM
(`aria-selected`) and the native assertion is that live timing data arrived. perf.trip is not used: the game only
publishes it when a budget trips.
"""
import pytest

import editor_checks
from editor_native import wait_native

PLUGIN = "DiaPerfInspector"
PANEL_DIR = "diaperfinspector"                    # dia://plugins/diaperfinspector/index.html
GET_STATE = "perf_inspector.get_state"

pytestmark = pytest.mark.journey(plugin="perfinspector", checks=["load_and_register"],
                                 game="cluichetest/DummyStage")


def _topic_count(state, name):
    return state.get("topics", {}).get(name, {}).get("count", 0)


def test_inspector_receives_timing_and_switches_tab(editor_client, editor_ui, live_game):
    with editor_checks.check("live_perf"):
        pb = editor_ui.plugin("pluginbrowser")
        with editor_checks.step("load the inspector from the plugin browser UI"):
            pb.wait_for("pb-list", timeout=30)
            pb.wait_for(f"pb-load-{PLUGIN}")
            pb.click(f"pb-load-{PLUGIN}")
            pb.wait_for(f"pb-unload-{PLUGIN}")
            wait_native(editor_client, "plugin_browser.get_available",
                        lambda r: any(p["typeId"] == PLUGIN and p["loaded"] for p in r["plugins"]), timeout=30)

        with editor_checks.step("native state connected with a perf.timing payload"):
            wait_native(editor_client, GET_STATE,
                        lambda r: r.get("connected") is True and _topic_count(r, "perf.timing") >= 1, timeout=30)

        pi = editor_ui.plugin(PANEL_DIR)
        with editor_checks.step("panel opens on the Frames tab"):
            pi.wait_for("pi-root", timeout=30)
            pi.wait_for("pi-tab-workers", timeout=30)
            if pi.attr("pi-tab-frames", "aria-selected") != "true":
                editor_checks.fail("Frames tab not selected before the click")

        with editor_checks.step("click the Workers tab: it becomes selected"):
            pi.click("pi-tab-workers")
            pi.wait_until(lambda: pi.attr("pi-tab-workers", "aria-selected") == "true", timeout=10)
            if pi.attr("pi-tab-frames", "aria-selected") != "false":
                editor_checks.fail("Frames tab still selected after switching to Workers")
