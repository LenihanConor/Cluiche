"""Entity inspector against a live game (EditorAutomation F7 task 5).

The `live_game` fixture starts CluicheTest on EntityTestStage and connects the editor to it. EntityInspectorModule
(SimPU) publishes `entity.inspect` periodically over the InspectorPublish stream. The journey loads the inspector
through the Plugin Browser UI, waits on native `entity_inspector.get_state` for the topic, then clicks one entity row.

Wiring proof only. Selection is UI-only state in this plug-in (no native selection), so the click is asserted on the
DOM (`data-selected`) and the native assertion is that the data the row came from arrived over the live connection.
"""
import pytest

import editor_checks
from editor_native import wait_native

PLUGIN = "DiaEntityInspector"
PANEL_DIR = "entityinspector"                     # dia://plugins/entityinspector/index.html
GET_STATE = "entity_inspector.get_state"

pytestmark = pytest.mark.journey(plugin="entityinspector", checks=["load_and_register"],
                                 game="cluichetest/EntityTestStage")


def _topic_count(state, name):
    return state.get("topics", {}).get(name, {}).get("count", 0)


def test_inspector_lists_and_selects_a_live_entity(editor_client, editor_ui, live_game):
    with editor_checks.check("live_entity"):
        pb = editor_ui.plugin("pluginbrowser")
        with editor_checks.step("load the inspector from the plugin browser UI"):
            pb.wait_for("pb-list", timeout=30)
            pb.wait_for(f"pb-load-{PLUGIN}")
            pb.click(f"pb-load-{PLUGIN}")
            pb.wait_for(f"pb-unload-{PLUGIN}")
            wait_native(editor_client, "plugin_browser.get_available",
                        lambda r: any(p["typeId"] == PLUGIN and p["loaded"] for p in r["plugins"]), timeout=30)

        with editor_checks.step("native state connected with an entity.inspect payload"):
            state = wait_native(
                editor_client, GET_STATE,
                lambda r: r.get("connected") is True and _topic_count(r, "entity.inspect") >= 1, timeout=30)
            entities = (state["topics"]["entity.inspect"].get("payload") or {}).get("entities") or []
            if not entities:
                editor_checks.fail("entity.inspect arrived with no entities")
            row = f"entity-row-{entities[0]['i']}"

        ei = editor_ui.plugin(PANEL_DIR)
        with editor_checks.step("panel shows the entity row"):
            ei.wait_for("ei-root", timeout=30)
            ei.wait_for(row, timeout=30)
            if ei.attr(row, "data-selected") != "false":
                editor_checks.fail(f"'{row}' selected before the click")

        with editor_checks.step("click the row: it becomes selected"):
            ei.click(row)
            ei.wait_until(lambda: ei.attr(row, "data-selected") == "true", timeout=10)
