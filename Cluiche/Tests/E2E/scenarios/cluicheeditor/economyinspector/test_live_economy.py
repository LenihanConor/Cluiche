"""Economy inspector against a live game (DiaInspectorDataContract migrate-economy-entity-ai AC1).

The `live_game` fixture starts CluicheTest on EconomyTestStage and connects the editor to it. EconomyInspectorModule (SimPU) publishes
economy.schema, economy.instances and economy.modifiers (economy.events only on an event) over the InspectorPublish stream; the journey loads the inspector through the Plugin Browser UI and
asserts its native get_state has received each topic at least once.
"""
import pytest

import editor_checks
from editor_native import wait_native

PLUGIN = "DiaEconomyInspector"
PREFIX = "economy_inspector"
TOPICS = ["economy.schema", "economy.instances", "economy.modifiers"]

pytestmark = pytest.mark.journey(plugin="economyinspector", checks=["load_and_register"],
                                 game="cluichetest/EconomyTestStage")


def _topic_count(state, name):
    return state.get("topics", {}).get(name, {}).get("count", 0)


def test_inspector_receives_every_topic(editor_client, editor_ui, live_game):
    with editor_checks.check("live_economy"):
        pb = editor_ui.plugin("pluginbrowser")
        with editor_checks.step("load the inspector from the plugin browser UI"):
            pb.wait_for("pb-list", timeout=30)
            pb.wait_for(f"pb-load-{PLUGIN}")
            pb.click(f"pb-load-{PLUGIN}")
            pb.wait_for(f"pb-unload-{PLUGIN}")
            wait_native(editor_client, "plugin_browser.get_available",
                        lambda r: any(p["typeId"] == PLUGIN and p["loaded"] for p in r["plugins"]), timeout=30)

        with editor_checks.step("every topic arrived at least once"):
            wait_native(
                editor_client, f"{PREFIX}.get_state",
                lambda r: r.get("connected") is True and all(_topic_count(r, t) >= 1 for t in TOPICS), timeout=30)
