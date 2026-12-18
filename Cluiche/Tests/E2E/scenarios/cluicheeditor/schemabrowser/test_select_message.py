"""Schema Browser journey (EditorAutomation F7 task 3): load the plug-in through the Plugin Browser UI
(load_and_register), reload it, then click the second message type in the list and assert the selection in the UI
(aria-selected) and in native state (schema_browser.get_state.selected, reported by the UI through schema.select).

Wiring proof only. The scan reads .diagamemessages files under the repo root, so the list holds the repo's schemas.
"""
import pytest

import editor_checks
from editor_native import wait_native

PLUGIN = "DiaSchemaBrowser"
PANEL_DIR = "schemabrowser"                          # dia://plugins/schemabrowser/index.html
GET_STATE = "schema_browser.get_state"

pytestmark = pytest.mark.journey(plugin="schemabrowser", checks=["load_and_register", "selection"],
                                 fixture="small_project")


def test_load_then_select_a_message_type(editor_client, editor_ui):
    added = editor_checks.load_and_register(ui=editor_ui, client=editor_client, plugin_type=PLUGIN,
                                            panel_dir=PANEL_DIR, ready_testid="sb-root", get_state_cmd=GET_STATE)
    assert GET_STATE in added, f"loading registered {sorted(added)}, not {GET_STATE}"

    pb = editor_ui.plugin("pluginbrowser")
    with editor_checks.step("load the plug-in again from the plugin browser UI"):
        pb.wait_for(f"pb-load-{PLUGIN}")
        pb.click(f"pb-load-{PLUGIN}")
        pb.wait_for(f"pb-unload-{PLUGIN}")

    sb = editor_ui.plugin(PANEL_DIR)
    with editor_checks.step("panel shows at least two message types and native state saw the scan"):
        sb.wait_for("sb-root", timeout=30)
        sb.wait_for("sb-msg-1", timeout=30)
        state = wait_native(editor_client, GET_STATE, lambda r: r["message_count"] >= 2 and r["selected"], timeout=30)
        assert state["loaded"] is True
    second_id = sb.attr("sb-msg-1", "data-message-id")
    assert second_id and second_id != state["selected"]

    editor_checks.selection(plugin=sb, client=editor_client, item_testid="sb-msg-1", get_state_cmd=GET_STATE,
                            native_selected=lambda r: r["selected"] == second_id)
