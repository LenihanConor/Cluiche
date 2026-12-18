"""AI inspector against a live game (DiaInspectorDataContract migrate-economy-entity-ai AC3).

The `live_game` fixture starts CluicheTest on AIDecisionTestStage and connects the editor to it. AIInspectorModule (SimPU) publishes
ai_budget.state, utility_ai.state, rules.state and htn.state over the InspectorPublish stream; the journey loads the inspector through
the Plugin Browser UI, asserts its native get_state has received each topic at least once, and that its panel rendered the tab content.
"""
import pytest

import editor_checks
from editor_native import wait_native

PLUGIN = "DiaAIInspector"
PREFIX = "ai_inspector"
TOPICS = ["ai_budget.state", "utility_ai.state", "rules.state", "htn.state"]

pytestmark = pytest.mark.journey(plugin="aiinspector", checks=["load_and_register"],
                                 game="cluichetest/AIDecisionTestStage")


def _topic_count(state, name):
    return state.get("topics", {}).get(name, {}).get("count", 0)


def test_inspector_receives_every_topic(editor_client, editor_ui, live_game):
    with editor_checks.check("live_ai"):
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

        with editor_checks.step("the panel rendered its connected content"):
            ai = editor_ui.plugin("aiinspector")
            ai.wait_for("connected-content", timeout=30)
