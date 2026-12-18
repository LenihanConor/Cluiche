"""Scene Editor journey (EditorAutomation F7 task 4): load the plug-in through the Plugin Browser UI
(load_and_register), reload it, let the panel open the first stage's scene (the fixture's alpha.diascene), then click
the scene's one entity and assert the selection in the UI (aria-selected) and in native state
(scene_editor.get_state.selection, reported by the UI through scene_editor.set_selection).

Wiring proof only. The fixture scene is a single layer and a single entity.
"""
import pytest

import editor_checks
from editor_native import wait_native

PLUGIN = "DiaSceneEditor"
PANEL_DIR = "sceneeditor"                         # dia://plugins/sceneeditor/index.html
GET_STATE = "scene_editor.get_state"
ITEM = "se-item-entity-small_spawn"

pytestmark = pytest.mark.journey(plugin="scene", checks=["load_and_register", "selection"], fixture="small_project")


def test_load_then_select_an_entity(editor_client, editor_ui):
    added = editor_checks.load_and_register(ui=editor_ui, client=editor_client, plugin_type=PLUGIN,
                                            panel_dir=PANEL_DIR, ready_testid="se-root", get_state_cmd=GET_STATE)
    assert GET_STATE in added, f"loading registered {sorted(added)}, not {GET_STATE}"

    pb = editor_ui.plugin("pluginbrowser")
    with editor_checks.step("load the plug-in again from the plugin browser UI"):
        pb.wait_for(f"pb-load-{PLUGIN}")
        pb.click(f"pb-load-{PLUGIN}")
        pb.wait_for(f"pb-unload-{PLUGIN}")

    se = editor_ui.plugin(PANEL_DIR)
    with editor_checks.step("panel opened the fixture scene and native state agrees"):
        se.wait_for("se-root", timeout=30)
        se.wait_for(ITEM, timeout=30)
        state = wait_native(editor_client, GET_STATE, lambda r: r["scene_loaded"], timeout=30)
        assert state["scene_path"].replace("\\", "/").endswith("alpha.diascene"), state

    editor_checks.selection(plugin=se, client=editor_client, item_testid=ITEM, get_state_cmd=GET_STATE,
                            native_selected=lambda r: r["selection"] == {"type": "entity", "id": "small_spawn"})
